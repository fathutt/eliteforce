#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <vector>

namespace df3 {

enum class FileAction : uint8_t {
	Added = 0,
	Modified,
	Deleted,
	Moved,
};

struct FileChangeEvent {
	int64_t watchId = 0;
	FileAction action = FileAction::Modified;
	std::string fullPath;      // canonical full path with '/' separators
	std::string originalPath;  // original root + '/' + relativePath
	std::string relativePath;  // path relative to watched root, '/' separators
	std::string rootDir;       // canonical watched root, '/' separators
};

// Thread-safe filesystem watcher over SpartanJ/efsw (MIT).
// Background callbacks only enqueue debounced entries under a mutex;
// poll() drains settled events strictly on the caller's thread.
class FileWatcher {
public:
	explicit FileWatcher(int debounceMs = 75);
	~FileWatcher();

	FileWatcher(const FileWatcher&) = delete;
	FileWatcher& operator=(const FileWatcher&) = delete;

	// Registers a directory for watching. Deduplicates via weakly_canonical.
	// Returns > 0 watch ID on success, 0 if missing, duplicate, or failed.
	int64_t addWatch(const std::string& directory, bool recursive = true);
	void removeWatch(int64_t watchId);

	void start();
	void stop();
	bool isRunning() const;
	size_t watchedDirCount() const;

	// Returns events that have been quiet for at least debounceMs.
	std::vector<FileChangeEvent> poll();

	static bool isIgnoredFilename(std::string_view filename);
	static std::string normalizeSlashes(std::string_view path);
	static std::string canonicalizeDir(const std::string& path);

private:
	struct Impl;
	std::unique_ptr<Impl> m_impl;
};

} // namespace df3
