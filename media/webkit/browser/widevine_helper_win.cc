// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/media/webkit/browser/widevine_helper_win.h"

#include <windows.h>

#include <array>
#include <atomic>
#include <optional>
#include <utility>

#include "base/command_line.h"
#include "base/containers/span.h"
#include "base/files/file_path.h"
#include "base/functional/bind.h"
#include "base/json/json_reader.h"
#include "base/json/json_writer.h"
#include "base/logging.h"
#include "base/memory/ref_counted.h"
#include "base/numerics/byte_conversions.h"
#include "base/path_service.h"
#include "base/process/launch.h"
#include "base/process/process.h"
#include "base/strings/strcat.h"
#include "base/strings/string_view_util.h"
#include "base/strings/utf_string_conversions.h"
#include "base/synchronization/waitable_event.h"
#include "base/task/bind_post_task.h"
#include "base/task/sequenced_task_runner.h"
#include "base/task/single_thread_task_runner.h"
#include "base/task/thread_pool.h"
#include "base/unguessable_token.h"
#include "base/win/scoped_handle.h"
#include "chrome/common/chrome_paths.h"
#include "compass/media/webkit/browser/widevine_helper_installer.h"

namespace compass::webkit {

namespace {

// Development: a helper that isn't the installed one.
constexpr char kHelperSwitch[] = "compass-widevine-helper";

constexpr base::TimeDelta kConnectTimeout = base::Seconds(30);
// A site's next page usually comes soon after its last.
constexpr base::TimeDelta kIdleTimeout = base::Seconds(30);
// The helper only sends states and key messages.
constexpr uint32_t kMaxIncomingFrame = 16 * 1024 * 1024;
// What may wait for the helper to read it: several times what a page keeps
// buffered (WebKitMseRelay::kMaxCachedBytesPerSourceBuffer).
constexpr size_t kMaxWaitingBytes = 256 * 1024 * 1024;

base::FilePath HelperPath() {
  const base::FilePath path =
      base::CommandLine::ForCurrentProcess()->GetSwitchValuePath(kHelperSwitch);
  return path.empty() ? WidevineHelperInstaller::Get().InstalledProgram()
                      : path;
}

}  // namespace

// The helper's process and pipe. Writes, after starting it, on one thread;
// reads on another; both block. Frames are widevine_helper/main.js's.
class WidevineHelperChannel
    : public base::RefCountedThreadSafe<WidevineHelperChannel> {
 public:
  using MessageCallback = base::RepeatingCallback<void(base::DictValue)>;

  // The callbacks run on this sequence; `on_ended` once, whatever ended it.
  WidevineHelperChannel(MessageCallback on_message, base::OnceClosure on_ended)
      : on_message_(base::BindPostTaskToCurrentDefault(std::move(on_message))),
        on_ended_(base::BindPostTaskToCurrentDefault(std::move(on_ended))) {}

  void Start(const base::FilePath& helper, const base::FilePath& data_dir) {
    writer_->PostTask(FROM_HERE,
                      base::BindOnce(&WidevineHelperChannel::DoStart, this,
                                     helper, data_dir));
  }

  void Write(std::string json, std::vector<uint8_t> data) {
    const size_t size = json.size() + data.size();
    if (waiting_bytes_.fetch_add(size) + size > kMaxWaitingBytes) {
      // It no longer reads. Its pages end, and with them what waits.
      LOG(ERROR) << "Widevine helper: it stopped reading";
      Stop();
      return;
    }
    writer_->PostTask(FROM_HERE,
                      base::BindOnce(&WidevineHelperChannel::DoWrite, this,
                                     std::move(json), std::move(data)));
  }

  // Closes the pipe, which ends the helper. Any thread.
  void Stop() { stop_.Signal(); }

 private:
  friend class base::RefCountedThreadSafe<WidevineHelperChannel>;
  ~WidevineHelperChannel() = default;

  static scoped_refptr<base::SingleThreadTaskRunner> CreateThread() {
    return base::ThreadPool::CreateSingleThreadTaskRunner(
        {base::MayBlock(), base::TaskPriority::USER_BLOCKING,
         base::TaskShutdownBehavior::CONTINUE_ON_SHUTDOWN},
        base::SingleThreadTaskRunnerThreadMode::DEDICATED);
  }

  void DoStart(const base::FilePath& helper, const base::FilePath& data_dir) {
    if (!Connect(helper, data_dir)) {
      Stop();
      std::move(on_ended_).Run();
      return;
    }
    connected_ = true;
    reader_->PostTask(FROM_HERE,
                      base::BindOnce(&WidevineHelperChannel::ReadLoop, this));
  }

  bool Connect(const base::FilePath& helper, const base::FilePath& data_dir) {
    const std::wstring name = base::StrCat(
        {L"\\\\.\\pipe\\compass-widevine-",
         base::UTF8ToWide(base::UnguessableToken::Create().ToString())});
    // The one instance of an unguessable name, for this machine only, with
    // the default access: the user's own processes. The helper's process id
    // is checked below.
    pipe_.Set(::CreateNamedPipeW(
        name.c_str(),
        PIPE_ACCESS_DUPLEX | FILE_FLAG_FIRST_PIPE_INSTANCE |
            FILE_FLAG_OVERLAPPED,
        PIPE_TYPE_BYTE | PIPE_READMODE_BYTE | PIPE_WAIT |
            PIPE_REJECT_REMOTE_CLIENTS,
        /*nMaxInstances=*/1, /*nOutBufferSize=*/1 << 20,
        /*nInBufferSize=*/1 << 16, /*nDefaultTimeOut=*/0, nullptr));
    if (!pipe_.is_valid()) {
      PLOG(ERROR) << "Widevine helper: no pipe";
      return false;
    }
    base::CommandLine command(helper);
    command.AppendSwitchNative("compass-pipe", name);
    command.AppendSwitchPath("compass-data", data_dir);
    base::Process process = base::LaunchProcess(command, base::LaunchOptions());
    if (!process.IsValid()) {
      PLOG(ERROR) << "Widevine helper: can't start " << helper;
      return false;
    }

    OVERLAPPED overlapped = {};
    base::WaitableEvent done;
    overlapped.hEvent = done.handle();
    if (!::ConnectNamedPipe(pipe_.get(), &overlapped)) {
      const DWORD error = ::GetLastError();
      if (error == ERROR_IO_PENDING) {
        const HANDLE handles[] = {done.handle(), stop_.handle(),
                                  process.Handle()};
        DWORD ignored = 0;
        if (::WaitForMultipleObjects(
                std::size(handles), handles, FALSE,
                static_cast<DWORD>(kConnectTimeout.InMilliseconds())) !=
            WAIT_OBJECT_0) {
          LOG(ERROR) << "Widevine helper: it didn't connect";
          ::CancelIoEx(pipe_.get(), &overlapped);
          ::GetOverlappedResult(pipe_.get(), &overlapped, &ignored, TRUE);
          process.Terminate(1, /*wait=*/false);
          return false;
        }
        if (!::GetOverlappedResult(pipe_.get(), &overlapped, &ignored, TRUE)) {
          PLOG(ERROR) << "Widevine helper: no connection";
          process.Terminate(1, /*wait=*/false);
          return false;
        }
      } else if (error != ERROR_PIPE_CONNECTED) {
        PLOG(ERROR) << "Widevine helper: no connection";
        process.Terminate(1, /*wait=*/false);
        return false;
      }
    }
    ULONG client = 0;
    if (!::GetNamedPipeClientProcessId(pipe_.get(), &client) ||
        client != process.Pid()) {
      LOG(ERROR) << "Widevine helper: another process connected";
      process.Terminate(1, /*wait=*/false);
      return false;
    }
    VLOG(1) << "Widevine helper: connected, process " << client;
    return true;
  }

  // Waits for an operation that `started` (or failed to); returns the bytes
  // done, or nothing once the pipe or the channel ended.
  std::optional<DWORD> Finish(BOOL started,
                              OVERLAPPED& overlapped,
                              base::WaitableEvent& done) {
    DWORD bytes = 0;
    if (!started && ::GetLastError() != ERROR_IO_PENDING) {
      return std::nullopt;
    }
    const HANDLE handles[] = {done.handle(), stop_.handle()};
    if (::WaitForMultipleObjects(std::size(handles), handles, FALSE,
                                 INFINITE) != WAIT_OBJECT_0) {
      ::CancelIoEx(pipe_.get(), &overlapped);
      ::GetOverlappedResult(pipe_.get(), &overlapped, &bytes, TRUE);
      return std::nullopt;
    }
    if (!::GetOverlappedResult(pipe_.get(), &overlapped, &bytes, TRUE) ||
        bytes == 0) {
      return std::nullopt;
    }
    return bytes;
  }

  bool WriteAll(base::span<const uint8_t> data) {
    while (!data.empty()) {
      OVERLAPPED overlapped = {};
      base::WaitableEvent done;
      overlapped.hEvent = done.handle();
      const BOOL started =
          ::WriteFile(pipe_.get(), data.data(), static_cast<DWORD>(data.size()),
                      nullptr, &overlapped);
      const std::optional<DWORD> bytes = Finish(started, overlapped, done);
      if (!bytes) {
        return false;
      }
      data = data.subspan(static_cast<size_t>(*bytes));
    }
    return true;
  }

  bool ReadAll(base::span<uint8_t> data) {
    while (!data.empty()) {
      OVERLAPPED overlapped = {};
      base::WaitableEvent done;
      overlapped.hEvent = done.handle();
      const BOOL started =
          ::ReadFile(pipe_.get(), data.data(), static_cast<DWORD>(data.size()),
                     nullptr, &overlapped);
      const std::optional<DWORD> bytes = Finish(started, overlapped, done);
      if (!bytes) {
        return false;
      }
      data = data.subspan(static_cast<size_t>(*bytes));
    }
    return true;
  }

  void DoWrite(const std::string& json, const std::vector<uint8_t>& data) {
    waiting_bytes_.fetch_sub(json.size() + data.size());
    if (!connected_ || stop_.IsSignaled()) {
      return;
    }
    const uint32_t json_size = static_cast<uint32_t>(json.size());
    const uint32_t size = 4 + json_size + static_cast<uint32_t>(data.size());
    if (!WriteAll(base::U32ToLittleEndian(size)) ||
        !WriteAll(base::U32ToLittleEndian(json_size)) ||
        !WriteAll(base::as_byte_span(json)) || !WriteAll(data)) {
      // The reader sees it too, and says so.
      Stop();
    }
  }

  void ReadLoop() {
    while (std::optional<base::DictValue> message = ReadFrame()) {
      on_message_.Run(std::move(*message));
    }
    Stop();
    std::move(on_ended_).Run();
    // `pipe_` closes with the channel, once the writer is done with it: the
    // helper ends then.
  }

  std::optional<base::DictValue> ReadFrame() {
    std::array<uint8_t, 4> head;
    if (!ReadAll(head)) {
      return std::nullopt;
    }
    const uint32_t size = base::U32FromLittleEndian(head);
    if (size < 4 || size > kMaxIncomingFrame || !ReadAll(head)) {
      return std::nullopt;
    }
    if (base::U32FromLittleEndian(head) != size - 4) {
      return std::nullopt;  // Nothing binary comes back.
    }
    std::vector<uint8_t> json(size - 4);
    if (!ReadAll(json)) {
      return std::nullopt;
    }
    return base::JSONReader::ReadDict(base::as_string_view(json),
                                      base::JSON_PARSE_RFC);
  }

  const scoped_refptr<base::SingleThreadTaskRunner> writer_ = CreateThread();
  const scoped_refptr<base::SingleThreadTaskRunner> reader_ = CreateThread();
  const MessageCallback on_message_;
  // Run by DoStart() if it fails, else by ReadLoop().
  base::OnceClosure on_ended_;
  base::WaitableEvent stop_{base::WaitableEvent::ResetPolicy::MANUAL};
  // Set before the reader starts and before any write.
  base::win::ScopedHandle pipe_;
  bool connected_ = false;  // The writer's.
  // Given to Write() and not yet being written. Any thread.
  std::atomic<size_t> waiting_bytes_ = 0;
};

// static
WidevineHelper& WidevineHelper::Get() {
  static base::NoDestructor<WidevineHelper> helper;
  return *helper;
}

WidevineHelper::WidevineHelper() = default;
WidevineHelper::~WidevineHelper() = default;

// static
bool WidevineHelper::IsInstalled() {
  return !HelperPath().empty();
}

int WidevineHelper::OpenPage(Page* page) {
  idle_.Stop();
  if (!channel_) {
    Start();
  }
  const int id = next_page_++;
  pages_[id] = page;
  channel_->Write(
      base::WriteJson(base::DictValue().Set("page", id).Set("op", "open"))
          .value_or(""),
      {});
  return id;
}

void WidevineHelper::ClosePage(int id) {
  if (!pages_.erase(id) || !channel_) {
    return;
  }
  channel_->Write(
      base::WriteJson(base::DictValue().Set("page", id).Set("op", "close"))
          .value_or(""),
      {});
  if (pages_.empty()) {
    idle_.Start(FROM_HERE, kIdleTimeout,
                base::BindOnce(&WidevineHelper::Stop, base::Unretained(this)));
  }
}

void WidevineHelper::Send(int id,
                          base::DictValue message,
                          std::vector<uint8_t> data) {
  if (!pages_.contains(id) || !channel_) {
    return;
  }
  std::optional<std::string> json = base::WriteJson(
      base::DictValue().Set("page", id).Set("m", std::move(message)));
  if (json) {
    channel_->Write(std::move(*json), std::move(data));
  }
}

void WidevineHelper::Start() {
  base::FilePath user_data;
  base::PathService::Get(chrome::DIR_USER_DATA, &user_data);
  channel_ = base::MakeRefCounted<WidevineHelperChannel>(
      base::BindRepeating(&WidevineHelper::OnMessage,
                          weak_factory_.GetWeakPtr()),
      base::BindOnce(&WidevineHelper::OnEnded, weak_factory_.GetWeakPtr()));
  channel_->Start(HelperPath(), user_data.AppendASCII("WidevineHelper"));
  WidevineHelperInstaller::Get().UpdateIfOlder();
}

void WidevineHelper::Stop() {
  weak_factory_.InvalidateWeakPtrs();
  if (channel_) {
    channel_->Stop();
    channel_.reset();
  }
}

void WidevineHelper::OnMessage(base::DictValue message) {
  if (const std::string* error = message.FindString("error")) {
    LOG(ERROR) << "Widevine helper: " << *error;
    return;  // It ends by itself.
  }
  auto it = pages_.find(message.FindInt("page").value_or(0));
  if (it == pages_.end()) {
    return;
  }
  Page* page = it->second;
  if (message.FindBool("gone").value_or(false)) {
    pages_.erase(it);
    page->OnHelperGone();
    return;
  }
  if (base::DictValue* m = message.FindDict("m")) {
    page->OnHelperMessage(std::move(*m));
  }
}

void WidevineHelper::OnEnded() {
  Stop();
  // In case it never started.
  WidevineHelperInstaller::Get().CheckInstalled();
  // One at a time, as telling a page can close others, or open one in a new
  // helper (whose ids are past these).
  const int end = next_page_;
  while (!pages_.empty() && pages_.begin()->first < end) {
    Page* page = pages_.begin()->second;
    pages_.erase(pages_.begin());
    page->OnHelperGone();
  }
}

}  // namespace compass::webkit
