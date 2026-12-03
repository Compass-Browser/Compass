// Copyright 2026 The Compass Authors
// Use of this source code is governed by a BSD-style license that can be
// found in the LICENSE file.

#include "compass/browser/ui/webui/easel/link_card_fetch.h"

#include <memory>
#include <string>
#include <vector>

#include "base/files/scoped_temp_dir.h"
#include "base/run_loop.h"
#include "base/test/bind.h"
#include "base/test/task_environment.h"
#include "base/test/test_future.h"
#include "compass/browser/easels/easel_store.h"
#include "net/http/http_status_code.h"
#include "services/data_decoder/public/cpp/test_support/in_process_data_decoder.h"
#include "services/network/public/cpp/resource_request.h"
#include "services/network/public/cpp/url_loader_completion_status.h"
#include "services/network/public/cpp/weak_wrapper_shared_url_loader_factory.h"
#include "services/network/public/mojom/url_response_head.mojom.h"
#include "services/network/test/test_url_loader_factory.h"
#include "services/network/test/test_utils.h"
#include "testing/gtest/include/gtest/gtest.h"
#include "third_party/skia/include/core/SkBitmap.h"
#include "ui/gfx/codec/png_codec.h"

namespace compass::easel {
namespace {

constexpr char kPage[] = "https://site.example/article";

std::string Png() {
  SkBitmap bitmap;
  bitmap.allocN32Pixels(40, 30);
  bitmap.eraseARGB(255, 10, 120, 200);
  std::optional<std::vector<uint8_t>> png =
      gfx::PNGCodec::EncodeBGRASkBitmap(bitmap, /*discard_transparency=*/true);
  return std::string(png->begin(), png->end());
}

class LinkCardFetchTest : public testing::Test {
 protected:
  LinkCardFetchTest() {
    factory_.SetInterceptor(
        base::BindLambdaForTesting([this](const network::ResourceRequest& r) {
          requests_.push_back(r);
        }));
  }

  void SetUp() override {
    ASSERT_TRUE(dir_.CreateUniqueTempDir());
    store_ = std::make_unique<easels::EaselStore>(dir_.GetPath());
    base::RunLoop loop;
    store_->WhenLoaded(loop.QuitClosure());
    loop.Run();
  }

  void Respond(const std::string& url,
               const std::string& body,
               const std::string& mime_type = "text/html",
               const std::string& charset = "",
               net::HttpStatusCode status = net::HTTP_OK) {
    network::mojom::URLResponseHeadPtr head =
        network::CreateURLResponseHead(status);
    head->mime_type = mime_type;
    head->charset = charset;
    factory_.AddResponse(GURL(url), std::move(head), body,
                         network::URLLoaderCompletionStatus(net::OK));
  }

  mojom::LinkContentPtr Fetch(const std::string& url = kPage,
                              bool with_store = true) {
    base::test::TestFuture<mojom::LinkContentPtr> done;
    LinkCardFetch fetch(
        GURL(url),
        base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
            &factory_),
        with_store ? store_->GetWeakPtr() : nullptr, done.GetCallback());
    fetch.Start();
    return done.Take();
  }

  std::vector<std::string> RequestedUrls() const {
    std::vector<std::string> urls;
    for (const network::ResourceRequest& r : requests_) {
      urls.push_back(r.url.spec());
    }
    return urls;
  }

  base::test::TaskEnvironment task_environment_;
  data_decoder::test::InProcessDataDecoder data_decoder_;
  network::TestURLLoaderFactory factory_;
  std::vector<network::ResourceRequest> requests_;
  base::ScopedTempDir dir_;
  std::unique_ptr<easels::EaselStore> store_;
};

TEST_F(LinkCardFetchTest, TitleDescriptionAndImageFromTheHead) {
  Respond(kPage,
          R"(<html><head><title>Fallback</title>
          <meta property="og:title" content="A &amp; B">
          <meta property="og:description" content="What it says">
          <meta property="og:image" content="/img/card.png">
          </head><body>text</body></html>)");
  Respond("https://site.example/img/card.png", Png(), "image/png");

  mojom::LinkContentPtr link = Fetch();
  EXPECT_EQ(link->url, kPage);
  EXPECT_EQ(link->title, "A & B");
  EXPECT_EQ(link->description, "What it says");
  ASSERT_FALSE(link->image_asset.empty());
  EXPECT_EQ(link->image_asset.size(), 64u);  // Its SHA-256, in hex.
  EXPECT_EQ(RequestedUrls(),
            (std::vector<std::string>{kPage,
                                      "https://site.example/img/card.png"}));
}

// A preview, not a visit: the site doesn't learn who added its link.
TEST_F(LinkCardFetchTest, NoCookiesForThePageOrItsImage) {
  Respond(kPage,
          R"(<meta property="og:image" content="https://cdn.example/i.png">)");
  Respond("https://cdn.example/i.png", Png(), "image/png");

  Fetch();
  ASSERT_EQ(requests_.size(), 2u);
  for (const network::ResourceRequest& r : requests_) {
    EXPECT_EQ(r.credentials_mode, network::mojom::CredentialsMode::kOmit)
        << r.url;
    EXPECT_EQ(r.method, "GET");
  }
}

// A PDF, an image, a download: a card with only the URL, and nothing more
// is read.
TEST_F(LinkCardFetchTest, NotHtmlIsJustTheUrl) {
  Respond(kPage, "%PDF-1.7 <title>not a title</title>", "application/pdf");

  mojom::LinkContentPtr link = Fetch();
  EXPECT_EQ(link->url, kPage);
  EXPECT_EQ(link->title, "");
  EXPECT_EQ(link->description, "");
  EXPECT_EQ(link->image_asset, "");
  EXPECT_EQ(requests_.size(), 1u);
}

TEST_F(LinkCardFetchTest, XhtmlAndNoMimeTypeAreRead) {
  Respond(kPage, "<title>XHTML</title>", "application/xhtml+xml");
  EXPECT_EQ(Fetch()->title, "XHTML");

  Respond("https://other.example/", "<title>Untyped</title>", "");
  EXPECT_EQ(Fetch("https://other.example/")->title, "Untyped");
}

// An HTTP error's page isn't read: no "Not Found" on the card.
TEST_F(LinkCardFetchTest, HttpErrorIsJustTheUrl) {
  Respond(kPage, "<title>Not Found</title>", "text/html", "",
          net::HTTP_NOT_FOUND);
  mojom::LinkContentPtr link = Fetch();
  EXPECT_EQ(link->url, kPage);
  EXPECT_EQ(link->title, "");
}

TEST_F(LinkCardFetchTest, NetworkFailureIsJustTheUrl) {
  factory_.AddResponse(GURL(kPage), network::CreateURLResponseHead(net::HTTP_OK),
                       "", network::URLLoaderCompletionStatus(
                               net::ERR_NAME_NOT_RESOLVED));
  mojom::LinkContentPtr link = Fetch();
  EXPECT_EQ(link->url, kPage);
  EXPECT_EQ(link->title, "");
  EXPECT_EQ(link->image_asset, "");
}

// The response's charset wins over the page's, which wins over guessing.
TEST_F(LinkCardFetchTest, Charsets) {
  // "Café" in Latin-1.
  const std::string latin1_title = "<title>Caf\xe9</title>";

  Respond(kPage, latin1_title, "text/html", "iso-8859-1");
  EXPECT_EQ(Fetch()->title, "Café");

  Respond("https://meta.example/",
          "<meta charset=\"iso-8859-1\">" + latin1_title);
  EXPECT_EQ(Fetch("https://meta.example/")->title, "Café");

  // No charset, not UTF-8: Windows-1252, as browsers do ("€" is 0x80).
  Respond("https://guess.example/", "<title>\x80 5</title>");
  EXPECT_EQ(Fetch("https://guess.example/")->title, "€ 5");

  Respond("https://utf8.example/", "<title>Café ☕</title>");
  EXPECT_EQ(Fetch("https://utf8.example/")->title, "Café ☕");
}

// Only the first megabyte is kept: the head is in there.
TEST_F(LinkCardFetchTest, ReadsOnlyTheFirstMegabyte) {
  std::string page = "<head><title>Big</title></head><body>";
  page.append(3 * LinkCardFetch::kMaxPageBytes, 'x');
  Respond(kPage, page);
  EXPECT_EQ(Fetch()->title, "Big");

  // A title past the first megabyte isn't seen.
  std::string late(LinkCardFetch::kMaxPageBytes, ' ');
  late += "<title>Too late</title>";
  Respond("https://late.example/", late);
  EXPECT_EQ(Fetch("https://late.example/")->title, "");
}

// A redirect: the image is relative to where the page ended up.
TEST_F(LinkCardFetchTest, ImageRelativeToTheFinalUrl) {
  net::RedirectInfo redirect;
  redirect.new_url = GURL("https://new.example/a/page");
  redirect.new_method = "GET";
  redirect.status_code = 301;
  network::TestURLLoaderFactory::Redirects redirects;
  redirects.push_back(
      {redirect, network::CreateURLResponseHead(net::HTTP_MOVED_PERMANENTLY)});
  network::mojom::URLResponseHeadPtr head =
      network::CreateURLResponseHead(net::HTTP_OK);
  head->mime_type = "text/html";
  factory_.AddResponse(
      GURL(kPage), std::move(head),
      R"(<meta property="og:image" content="pic.png"><title>Moved</title>)",
      network::URLLoaderCompletionStatus(net::OK), std::move(redirects));
  Respond("https://new.example/a/pic.png", Png(), "image/png");

  mojom::LinkContentPtr link = Fetch();
  EXPECT_EQ(link->url, kPage);
  EXPECT_EQ(link->title, "Moved");
  EXPECT_FALSE(link->image_asset.empty());
  EXPECT_EQ(RequestedUrls().back(), "https://new.example/a/pic.png");
}

// Whatever fails with the image, the card keeps its text.
TEST_F(LinkCardFetchTest, ImageFailuresKeepTheText) {
  const std::string page =
      R"(<title>T</title><meta property="og:image" content="/i.png">)";

  // Not an image.
  Respond(kPage, page);
  Respond("https://site.example/i.png", "<html>nope</html>", "image/png");
  mojom::LinkContentPtr link = Fetch();
  EXPECT_EQ(link->title, "T");
  EXPECT_EQ(link->image_asset, "");

  // Empty.
  Respond("https://site.example/i.png", "", "image/png");
  link = Fetch();
  EXPECT_EQ(link->title, "T");
  EXPECT_EQ(link->image_asset, "");

  // Failed.
  factory_.AddResponse(GURL("https://site.example/i.png"),
                       network::CreateURLResponseHead(net::HTTP_OK), "",
                       network::URLLoaderCompletionStatus(net::ERR_FAILED));
  link = Fetch();
  EXPECT_EQ(link->title, "T");
  EXPECT_EQ(link->image_asset, "");
}

// Past 5 MB the image isn't downloaded whole.
TEST_F(LinkCardFetchTest, TooLargeImageIsDropped) {
  Respond(kPage, R"(<title>T</title><meta property="og:image" content="/i">)");
  Respond("https://site.example/i",
          Png() + std::string(LinkCardFetch::kMaxImageBytes, '\0'),
          "image/png");
  mojom::LinkContentPtr link = Fetch();
  EXPECT_EQ(link->title, "T");
  EXPECT_EQ(link->image_asset, "");
}

// No store (the easel's profile went away): no image is fetched.
TEST_F(LinkCardFetchTest, NoStoreNoImage) {
  Respond(kPage, R"(<title>T</title><meta property="og:image" content="/i">)");
  mojom::LinkContentPtr link = Fetch(kPage, /*with_store=*/false);
  EXPECT_EQ(link->title, "T");
  EXPECT_EQ(link->image_asset, "");
  EXPECT_EQ(requests_.size(), 1u);
}

// The same image twice is one asset.
TEST_F(LinkCardFetchTest, SameImageSameAsset) {
  Respond(kPage, R"(<meta property="og:image" content="/i.png">)");
  Respond("https://other.example/",
          R"(<meta property="og:image" content="https://site.example/i.png">)");
  Respond("https://site.example/i.png", Png(), "image/png");
  const std::string first = Fetch()->image_asset;
  EXPECT_FALSE(first.empty());
  EXPECT_EQ(Fetch("https://other.example/")->image_asset, first);
}

// The caller may delete the fetch from its callback.
TEST_F(LinkCardFetchTest, DeletingInTheCallbackIsSafe) {
  Respond(kPage, "<title>T</title>");
  base::RunLoop loop;
  std::unique_ptr<LinkCardFetch> fetch;
  fetch = std::make_unique<LinkCardFetch>(
      GURL(kPage),
      base::MakeRefCounted<network::WeakWrapperSharedURLLoaderFactory>(
          &factory_),
      store_->GetWeakPtr(),
      base::BindLambdaForTesting([&](mojom::LinkContentPtr link) {
        EXPECT_EQ(link->title, "T");
        fetch.reset();
        loop.Quit();
      }));
  fetch->Start();
  loop.Run();
  EXPECT_FALSE(fetch);
  task_environment_.RunUntilIdle();
}

}  // namespace
}  // namespace compass::easel
