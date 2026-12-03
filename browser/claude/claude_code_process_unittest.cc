// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/claude/claude_code_process.h"

#include <memory>
#include <string>
#include <vector>

#include "base/files/file_path.h"
#include "base/files/file_util.h"
#include "base/files/scoped_temp_dir.h"
#include "base/functional/callback_helpers.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "base/threading/platform_thread.h"
#include "base/time/time.h"
#include "base/timer/timer.h"
#include "testing/gmock/include/gmock/gmock.h"
#include "testing/gtest/include/gtest/gtest.h"

namespace compass::claude {
namespace {

using testing::ElementsAre;

// Runs scripts with /bin/sh in place of `claude`: the pipes, the lines and
// the exit are the same.
class ClaudeCodeProcessTest : public testing::Test {
 protected:
  void SetUp() override { ASSERT_TRUE(dir_.CreateUniqueTempDir()); }

  std::unique_ptr<ClaudeCodeProcess> Run(const std::string& script) {
    return ClaudeCodeProcess::Start(
        base::FilePath("/bin/sh"), {"-c", script}, dir_.GetPath(),
        base::BindLambdaForTesting(
            [this](std::string line) { lines_.push_back(std::move(line)); }),
        exit_.GetCallback());
  }

  // Runs |script| to its end; its exit code.
  int RunToExit(const std::string& script) {
    std::unique_ptr<ClaudeCodeProcess> process = Run(script);
    EXPECT_TRUE(process);
    return process ? exit_.Take() : -2;
  }

  base::test::TaskEnvironment task_environment_;
  base::ScopedTempDir dir_;
  std::vector<std::string> lines_;
  base::test::TestFuture<int> exit_;
};

TEST_F(ClaudeCodeProcessTest, LinesThenExit) {
  EXPECT_EQ(RunToExit("printf 'one\\ntwo\\n'; exit 3"), 3);
  EXPECT_THAT(lines_, ElementsAre("one", "two"));
}

// stream-json lines from Windows end in \r\n; blank lines say nothing; the
// last line may have no newline.
TEST_F(ClaudeCodeProcessTest, CrlfBlankLinesAndALastLineWithoutNewline) {
  EXPECT_EQ(RunToExit("printf 'a\\r\\n\\n\\r\\nb\\n\\nlast'"), 0);
  EXPECT_THAT(lines_, ElementsAre("a", "b", "last"));
}

// stderr comes in the same pipe: an error message is seen.
TEST_F(ClaudeCodeProcessTest, StderrIsOutputToo) {
  EXPECT_EQ(RunToExit("echo out; echo err >&2; exit 1"), 1);
  EXPECT_THAT(lines_, ElementsAre("out", "err"));
}

// A line written in pieces is one line.
TEST_F(ClaudeCodeProcessTest, LinesAcrossWrites) {
  EXPECT_EQ(RunToExit("printf '{\"a\":'; sleep 0.1; printf '1}\\n'"), 0);
  EXPECT_THAT(lines_, ElementsAre("{\"a\":1}"));
}

// More than one read's worth (64 KB) in a line.
TEST_F(ClaudeCodeProcessTest, LongLine) {
  EXPECT_EQ(RunToExit("head -c 200000 /dev/zero | tr '\\0' x; echo; echo end"),
            0);
  ASSERT_EQ(lines_.size(), 2u);
  EXPECT_EQ(lines_[0], std::string(200000, 'x'));
  EXPECT_EQ(lines_[1], "end");
}

TEST_F(ClaudeCodeProcessTest, RunsInTheDirectory) {
  ASSERT_TRUE(base::WriteFile(dir_.GetPath().AppendASCII("marker"), "here"));
  EXPECT_EQ(RunToExit("cat marker; echo"), 0);
  EXPECT_THAT(lines_, ElementsAre("here"));
}

TEST_F(ClaudeCodeProcessTest, ArgumentsArePassedAsGiven) {
  std::unique_ptr<ClaudeCodeProcess> process = ClaudeCodeProcess::Start(
      base::FilePath("/bin/sh"),
      {"-c", "for a in \"$@\"; do echo \"[$a]\"; done", "sh", "two words",
       "", "--flag=\"q\""},
      dir_.GetPath(),
      base::BindLambdaForTesting(
          [this](std::string line) { lines_.push_back(std::move(line)); }),
      exit_.GetCallback());
  ASSERT_TRUE(process);
  EXPECT_EQ(exit_.Take(), 0);
  EXPECT_THAT(lines_, ElementsAre("[two words]", "[]", "[--flag=\"q\"]"));
}

// stdin takes what's written, in order; closing it isn't needed for lines
// to come back.
TEST_F(ClaudeCodeProcessTest, StdinInOrder) {
  std::unique_ptr<ClaudeCodeProcess> process =
      Run("while read -r l; do echo \"got $l\"; "
          "[ \"$l\" = quit ] && exit 7; done");
  ASSERT_TRUE(process);
  process->Write("first\n");
  process->Write("sec");
  process->Write("ond\n");
  process->Write("quit\n");
  EXPECT_EQ(exit_.Take(), 7);
  EXPECT_THAT(lines_, ElementsAre("got first", "got second", "got quit"));
}

// Writing after it exited doesn't crash or block.
TEST_F(ClaudeCodeProcessTest, WriteAfterExit) {
  std::unique_ptr<ClaudeCodeProcess> process = Run("exit 0");
  ASSERT_TRUE(process);
  EXPECT_EQ(exit_.Take(), 0);
  process->Write(std::string(1024 * 1024, 'x'));
  process->Write("more\n");
  task_environment_.RunUntilIdle();
}

TEST_F(ClaudeCodeProcessTest, ProgramThatIsntThere) {
  std::unique_ptr<ClaudeCodeProcess> process = ClaudeCodeProcess::Start(
      dir_.GetPath().AppendASCII("no-such-claude"), {}, dir_.GetPath(),
      base::DoNothing(), base::DoNothing());
  // Null, or a process that fails straight away: never a hang.
  if (process) {
    base::RunLoop().RunUntilIdle();
  }
}

// Destroying it ends the process, and no callback runs after.
TEST_F(ClaudeCodeProcessTest, DestroyingEndsItQuietly) {
  const base::FilePath marker = dir_.GetPath().AppendASCII("started");
  bool exited = false;
  std::unique_ptr<ClaudeCodeProcess> process = ClaudeCodeProcess::Start(
      base::FilePath("/bin/sh"),
      {"-c", "touch started; echo ready; while :; do echo tick; sleep 0.05; "
             "done"},
      dir_.GetPath(),
      base::BindLambdaForTesting(
          [&](std::string line) { lines_.push_back(std::move(line)); }),
      base::BindLambdaForTesting([&](int) { exited = true; }));
  ASSERT_TRUE(process);
  // Wait for its first line.
  base::RunLoop loop;
  base::RepeatingTimer poll;
  poll.Start(FROM_HERE, base::Milliseconds(10),
             base::BindLambdaForTesting([&] {
               if (!lines_.empty()) {
                 loop.Quit();
               }
             }));
  loop.Run();
  poll.Stop();
  EXPECT_EQ(lines_.front(), "ready");
  EXPECT_TRUE(base::PathExists(marker));

  process.reset();
  const size_t seen = lines_.size();
  // Its output may still be arriving on the pool; none of it reaches us.
  base::PlatformThread::Sleep(base::Milliseconds(300));
  task_environment_.RunUntilIdle();
  EXPECT_EQ(lines_.size(), seen);
  EXPECT_FALSE(exited);
}

}  // namespace
}  // namespace compass::claude
