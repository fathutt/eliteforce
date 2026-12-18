// Unit tests for df3::FileWatcher (ENG-14):
// - Temp/hidden filename filtering
// - Canonical directory deduplication
// - Real temp dir: burst write debounce/coalescing, ignored files, nested subdirs,
//   atomic rename, deletion, and clean teardown.

#include "src/core/file_watcher.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <fstream>
#include <string>
#include <thread>
#include <vector>

namespace fs = std::filesystem;

static int g_failures = 0;

#define CHECK(cond, msg)                                                      \
	do {                                                                      \
		if (!(cond)) {                                                        \
			std::fprintf(stderr, "FAIL (%s:%d): %s\n", __FILE__, __LINE__,    \
			             (msg));                                              \
			++g_failures;                                                     \
		}                                                                     \
	} while (0)

static void writeText(const fs::path& p, const std::string& content) {
	std::ofstream out(p, std::ios::binary | std::ios::trunc);
	out.write(content.data(), static_cast<std::streamsize>(content.size()));
	out.flush();
}

static std::vector<df3::FileChangeEvent> waitForEvents(
	df3::FileWatcher& watcher,
	int timeoutMs
) {
	const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(timeoutMs);
	std::vector<df3::FileChangeEvent> all;
	while (std::chrono::steady_clock::now() < deadline) {
		auto batch = watcher.poll();
		if (!batch.empty()) {
			all.insert(all.end(), batch.begin(), batch.end());
			// Give a brief extra tick to make sure no stray duplicate arrives
			std::this_thread::sleep_for(std::chrono::milliseconds(40));
			auto tail = watcher.poll();
			all.insert(all.end(), tail.begin(), tail.end());
			return all;
		}
		std::this_thread::sleep_for(std::chrono::milliseconds(15));
	}
	return all;
}

static void testFilenameFilter() {
	CHECK(df3::FileWatcher::isIgnoredFilename(""), "empty filename ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename(".hidden"), "dotfile ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename(".foo.swp"), "dot swp ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename("wall.dfm~"), "tilde backup ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename("wall.dfm.tmp"), ".tmp ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename("wall.dfm.TMP"), ".TMP ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename("wall.dfm.swp"), ".swp ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename("wall.dfm.swx"), ".swx ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename("wall.png.part"), ".part ignored");
	CHECK(df3::FileWatcher::isIgnoredFilename("wall.png.crdownload"), ".crdownload ignored");

	CHECK(!df3::FileWatcher::isIgnoredFilename("wall.dfm"), ".dfm accepted");
	CHECK(!df3::FileWatcher::isIgnoredFilename("texture/yavin/wall.png"), ".png accepted");
	CHECK(!df3::FileWatcher::isIgnoredFilename("shaders.pak"), "shaders.pak accepted");
	CHECK(!df3::FileWatcher::isIgnoredFilename("shaders/spv/bloom_frag_spv.spv"), ".spv accepted");
	CHECK(!df3::FileWatcher::isIgnoredFilename("rml/df3.rcss"), ".rcss accepted");
}

static void testRealDirectoryWatching(const fs::path& baseDir) {
	std::error_code ec;
	fs::remove_all(baseDir, ec);
	fs::create_directories(baseDir / "sub" / "nested", ec);
	fs::create_directories(baseDir / "shaders" / "spv", ec);
	CHECK(!ec, "create temp watch dir");

	df3::FileWatcher watcher(75);
	const int64_t id1 = watcher.addWatch(baseDir.string(), true);
	CHECK(id1 > 0, "addWatch returns positive id");

	// Duplicate watch (even with trailing slash / dot segment) must deduplicate
	const int64_t idDup = watcher.addWatch((baseDir / ".").string(), true);
	CHECK(idDup == 0, "duplicate watch deduplicated");
	CHECK(watcher.watchedDirCount() == 1, "watchedDirCount == 1");

	// Non-existent dir must return 0
	CHECK(watcher.addWatch((baseDir / "does_not_exist").string(), true) == 0, "missing dir returns 0");

	watcher.start();
	CHECK(watcher.isRunning(), "watcher isRunning after start");
	// Let efsw initialize its inotify watches
	std::this_thread::sleep_for(std::chrono::milliseconds(80));
	(void)watcher.poll();

	// 1. Ignored temp/swap files produce zero events
	writeText(baseDir / "scratch.tmp", "temp1");
	writeText(baseDir / "backup.dfm~", "tilde");
	writeText(baseDir / ".vim.swp", "swap");
	writeText(baseDir / "dl.part", "part");
	std::this_thread::sleep_for(std::chrono::milliseconds(160));
	{
		auto evs = watcher.poll();
		CHECK(evs.empty(), "ignored temp/swap/dot files produce no events");
	}

	// 2. Burst of 5 rapid writes to the same file must debounce into 1 event
	const fs::path burstFile = baseDir / "material.dfm";
	for (int i = 0; i < 5; ++i) {
		writeText(burstFile, "@version 2\n@kind dfm\n# edit " + std::to_string(i) + "\nmaterial {\n}\n");
		std::this_thread::sleep_for(std::chrono::milliseconds(10));
	}
	// Immediately after writes, debounce window has not elapsed yet
	{
		auto tooSoon = watcher.poll();
		CHECK(tooSoon.empty(), "debounce suppresses premature poll");
	}
	{
		auto evs = waitForEvents(watcher, 1500);
		CHECK(evs.size() == 1, "burst of 5 writes coalesced into 1 event");
		if (!evs.empty()) {
			CHECK(evs[0].relativePath == "material.dfm", "relativePath == material.dfm");
			CHECK(evs[0].action == df3::FileAction::Added || evs[0].action == df3::FileAction::Modified,
			      "burst action is Added or Modified");
		}
	}

	// 3. Atomic save (write .tmp then rename to final name) delivers final name
	const fs::path tmpPath = baseDir / "atomic.rml.tmp";
	const fs::path finalPath = baseDir / "atomic.rml";
	writeText(tmpPath, "<rml><body/></rml>");
	fs::rename(tmpPath, finalPath, ec);
	CHECK(!ec, "atomic rename succeeded");
	{
		auto evs = waitForEvents(watcher, 1500);
		CHECK(evs.size() == 1, "atomic rename produces 1 event");
		if (!evs.empty()) {
			CHECK(evs[0].relativePath == "atomic.rml", "atomic rename reports target filename");
		}
	}

	// 4. Nested subdirectory file change
	const fs::path nestedFile = baseDir / "sub" / "nested" / "tile.png";
	writeText(nestedFile, "PNGDATA");
	{
		auto evs = waitForEvents(watcher, 1500);
		CHECK(evs.size() == 1, "nested subdir file produces 1 event");
		if (!evs.empty()) {
			CHECK(evs[0].relativePath == "sub/nested/tile.png", "nested relativePath uses forward slashes");
		}
	}

	// 5. File deletion
	fs::remove(nestedFile, ec);
	CHECK(!ec, "remove nested file");
	{
		auto evs = waitForEvents(watcher, 1500);
		CHECK(evs.size() == 1, "delete produces 1 event");
		if (!evs.empty()) {
			CHECK(evs[0].relativePath == "sub/nested/tile.png", "delete relativePath matches");
			CHECK(evs[0].action == df3::FileAction::Deleted, "delete action == Deleted");
		}
	}

	// 5b. SHD-18: loose .spv shader atomic write in shaders/spv/
	const fs::path spvTmp = baseDir / "shaders" / "spv" / "bloom_frag_spv.spv.tmp";
	const fs::path spvFinal = baseDir / "shaders" / "spv" / "bloom_frag_spv.spv";
	const char spvBytes[20] = {
		0x03, 0x02, 0x23, 0x07,
		0x00, 0x06, 0x01, 0x00,
		0x00, 0x00, 0x00, 0x00,
		0x10, 0x00, 0x00, 0x00,
		0x00, 0x00, 0x00, 0x00
	};
	writeText(spvTmp, std::string(spvBytes, sizeof(spvBytes)));
	fs::rename(spvTmp, spvFinal, ec);
	CHECK(!ec, "atomic .spv rename succeeded");
	{
		auto evs = waitForEvents(watcher, 1500);
		bool sawSpv = false;
		for (const auto& ev : evs) {
			if (ev.relativePath == "shaders/spv/bloom_frag_spv.spv" &&
			    ev.action != df3::FileAction::Deleted) {
				sawSpv = true;
			}
		}
		CHECK(sawSpv, "loose .spv shader change detected by FileWatcher");
	}

	// 6. Clean idempotent teardown
	watcher.stop();
	CHECK(!watcher.isRunning(), "isRunning false after stop");
	watcher.stop(); // idempotent

	fs::remove_all(baseDir, ec);
}

int main(int argc, char** argv) {
	testFilenameFilter();

	fs::path baseDir = (argc > 1 && argv[1] && argv[1][0])
		? fs::path(argv[1])
		: (fs::temp_directory_path() / "df3_file_watcher_test");
	testRealDirectoryWatching(baseDir);

	if (g_failures != 0) {
		std::fprintf(stderr, "file_watcher_test: %d failure(s)\n", g_failures);
		return 1;
	}
	std::printf("file_watcher_test: OK\n");
	return 0;
}
