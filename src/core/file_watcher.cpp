#include "file_watcher.h"

#include <efsw/efsw.hpp>

#include <algorithm>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <mutex>
#include <unordered_map>
#include <unordered_set>

namespace df3 {

namespace {

using Clock = std::chrono::steady_clock;

#ifdef _WIN32
std::string toLowerAscii(std::string_view s) {
	std::string out;
	out.reserve(s.size());
	for (unsigned char c : s) {
		out.push_back(static_cast<char>(std::tolower(c)));
	}
	return out;
}
#endif

bool endsWithIgnoreCase(std::string_view value, std::string_view suffix) {
	if (value.size() < suffix.size()) {
		return false;
	}
	const size_t offset = value.size() - suffix.size();
	for (size_t i = 0; i < suffix.size(); ++i) {
		const unsigned char a = static_cast<unsigned char>(value[offset + i]);
		const unsigned char b = static_cast<unsigned char>(suffix[i]);
		if (std::tolower(a) != std::tolower(b)) {
			return false;
		}
	}
	return true;
}

FileAction mapAction(efsw::Action action) {
	switch (action) {
		case efsw::Actions::Add:      return FileAction::Added;
		case efsw::Actions::Delete:   return FileAction::Deleted;
		case efsw::Actions::Modified: return FileAction::Modified;
		case efsw::Actions::Moved:    return FileAction::Moved;
		default:                      return FileAction::Modified;
	}
}

std::string stripTrailingSlash(std::string s) {
	while (s.size() > 1 && s.back() == '/') {
		// Preserve Windows drive root like "C:/"
		if (s.size() == 3 && std::isalpha(static_cast<unsigned char>(s[0])) && s[1] == ':') {
			break;
		}
		s.pop_back();
	}
	return s;
}

std::string joinPath(const std::string& dir, const std::string& name) {
	if (dir.empty()) {
		return name;
	}
	if (name.empty()) {
		return dir;
	}
	if (dir.back() == '/') {
		return dir + name;
	}
	return dir + "/" + name;
}

std::string computeRelativePath(const std::string& fullPath, const std::string& rootDir) {
	if (rootDir.empty()) {
		return fullPath;
	}
	if (fullPath.size() > rootDir.size()) {
#ifdef _WIN32
		const bool prefixMatch = toLowerAscii(std::string_view(fullPath).substr(0, rootDir.size())) ==
		                         toLowerAscii(rootDir);
#else
		const bool prefixMatch = fullPath.compare(0, rootDir.size(), rootDir) == 0;
#endif
		if (prefixMatch && fullPath[rootDir.size()] == '/') {
			return fullPath.substr(rootDir.size() + 1);
		}
	}
	return fullPath;
}

struct WatchEntry {
	std::string canonicalRoot;
	std::string originalRoot;
};

struct PendingEntry {
	FileChangeEvent event;
	Clock::time_point lastTouched;
};

} // namespace

struct FileWatcher::Impl {
	struct Listener final : public efsw::FileWatchListener {
		Impl* owner = nullptr;

		void handleFileAction(
			efsw::WatchID watchid,
			const std::string& dir,
			const std::string& filename,
			efsw::Action action,
			std::string /*oldFilename*/
		) override {
			if (!owner || filename.empty()) {
				return;
			}
			const std::string normFile = FileWatcher::normalizeSlashes(filename);
			if (FileWatcher::isIgnoredFilename(normFile)) {
				return;
			}

			std::string normDir = stripTrailingSlash(FileWatcher::normalizeSlashes(dir));
			std::string fullPath = joinPath(normDir, normFile);
			const FileAction mapped = mapAction(action);
			const auto now = Clock::now();

			std::lock_guard<std::mutex> lock(owner->mutex);
			auto itRoot = owner->watchRoots.find(static_cast<int64_t>(watchid));
			if (itRoot == owner->watchRoots.end()) {
				return;
			}

			const std::string& canonicalRoot = itRoot->second.canonicalRoot;
			const std::string& originalRoot = itRoot->second.originalRoot;
			const std::string relPath = computeRelativePath(fullPath, canonicalRoot);

			// Also ignore events inside hidden directories (e.g. ".git/...")
			size_t segStart = 0;
			while (segStart < relPath.size()) {
				size_t segEnd = relPath.find('/', segStart);
				if (segEnd == std::string::npos) {
					segEnd = relPath.size();
				}
				if (segEnd > segStart && relPath[segStart] == '.') {
					return;
				}
				segStart = segEnd + 1;
			}

			FileChangeEvent ev;
			ev.watchId = static_cast<int64_t>(watchid);
			ev.action = mapped;
			ev.fullPath = fullPath;
			ev.relativePath = relPath;
			ev.rootDir = canonicalRoot;
			ev.originalPath = joinPath(originalRoot, relPath);

			std::string key =
#ifdef _WIN32
				toLowerAscii(fullPath);
#else
				fullPath;
#endif
			auto it = owner->pending.find(key);
			if (it == owner->pending.end()) {
				owner->pending.emplace(std::move(key), PendingEntry{std::move(ev), now});
			} else {
				// Coalesce burst events; preserve Added across immediate Modify,
				// but let Delete or subsequent Add/Modify/Move supersede.
				if (it->second.event.action == FileAction::Added && mapped == FileAction::Modified) {
					ev.action = FileAction::Added;
				}
				it->second.event = std::move(ev);
				it->second.lastTouched = now;
			}
		}
	};

	std::chrono::milliseconds debounce{75};
	std::mutex mutex;
	std::unordered_map<int64_t, WatchEntry> watchRoots;
	std::unordered_set<std::string> watchedCanonicalKeys;
	std::unordered_map<std::string, PendingEntry> pending;
	bool running = false;

	// Destruction order matters: watcher MUST be destroyed BEFORE listener
	// so the background thread can never invoke a destroyed listener.
	std::unique_ptr<Listener> listener;
	std::unique_ptr<efsw::FileWatcher> watcher;

	explicit Impl(int debounceMs)
		: debounce(std::max(0, debounceMs))
		, listener(std::make_unique<Listener>())
		, watcher(std::make_unique<efsw::FileWatcher>()) {
		listener->owner = this;
	}

	~Impl() {
		shutdown();
	}

	void shutdown() {
		// Destroy efsw::FileWatcher first so its background thread joins
		// cleanly before clearing state or destroying the listener.
		watcher.reset();
		{
			std::lock_guard<std::mutex> lock(mutex);
			watchRoots.clear();
			watchedCanonicalKeys.clear();
			pending.clear();
			running = false;
		}
		if (listener) {
			listener->owner = nullptr;
		}
	}
};

FileWatcher::FileWatcher(int debounceMs)
	: m_impl(std::make_unique<Impl>(debounceMs)) {}

FileWatcher::~FileWatcher() {
	stop();
}

std::string FileWatcher::normalizeSlashes(std::string_view path) {
	std::string out(path);
	std::replace(out.begin(), out.end(), '\\', '/');
	// Collapse redundant internal slashes (preserve leading UNC "//" on Windows)
	std::string collapsed;
	collapsed.reserve(out.size());
	for (size_t i = 0; i < out.size(); ++i) {
		if (out[i] == '/' && !collapsed.empty() && collapsed.back() == '/') {
			if (i == 1) {
				collapsed.push_back(out[i]);
			}
			continue;
		}
		collapsed.push_back(out[i]);
	}
	return collapsed;
}

std::string FileWatcher::canonicalizeDir(const std::string& path) {
	if (path.empty()) {
		return {};
	}
	std::error_code ec;
	std::filesystem::path p(path);
	std::filesystem::path canon = std::filesystem::weakly_canonical(p, ec);
	if (ec) {
		canon = p.lexically_normal();
	}
	return stripTrailingSlash(normalizeSlashes(canon.generic_string()));
}

bool FileWatcher::isIgnoredFilename(std::string_view filename) {
	if (filename.empty()) {
		return true;
	}
	// Extract basename in case a relative path was passed
	const size_t slash = filename.find_last_of("/\\");
	const std::string_view base = (slash == std::string_view::npos) ? filename : filename.substr(slash + 1);
	if (base.empty()) {
		return true;
	}
	if (base.front() == '.') {
		return true;
	}
	if (base.back() == '~') {
		return true;
	}
	if (endsWithIgnoreCase(base, ".tmp") ||
		endsWithIgnoreCase(base, ".swp") ||
		endsWithIgnoreCase(base, ".swx") ||
		endsWithIgnoreCase(base, ".part") ||
		endsWithIgnoreCase(base, ".crdownload")) {
		return true;
	}
	return false;
}

int64_t FileWatcher::addWatch(const std::string& directory, bool recursive) {
	if (!m_impl || directory.empty()) {
		return 0;
	}
	if (!m_impl->watcher) {
		m_impl->listener->owner = m_impl.get();
		m_impl->watcher = std::make_unique<efsw::FileWatcher>();
	}

	std::error_code ec;
	if (!std::filesystem::is_directory(directory, ec) || ec) {
		return 0;
	}

	const std::string canonicalRoot = canonicalizeDir(directory);
	const std::string originalRoot = stripTrailingSlash(normalizeSlashes(directory));
	if (canonicalRoot.empty()) {
		return 0;
	}

	const std::string dedupKey =
#ifdef _WIN32
		toLowerAscii(canonicalRoot);
#else
		canonicalRoot;
#endif

	{
		std::lock_guard<std::mutex> lock(m_impl->mutex);
		if (m_impl->watchedCanonicalKeys.find(dedupKey) != m_impl->watchedCanonicalKeys.end()) {
			return 0;
		}
	}

	const efsw::WatchID id = m_impl->watcher->addWatch(canonicalRoot, m_impl->listener.get(), recursive);
	if (id <= 0) {
		return 0;
	}

	{
		std::lock_guard<std::mutex> lock(m_impl->mutex);
		m_impl->watchRoots[static_cast<int64_t>(id)] = WatchEntry{canonicalRoot, originalRoot};
		m_impl->watchedCanonicalKeys.insert(dedupKey);
	}
	return static_cast<int64_t>(id);
}

void FileWatcher::removeWatch(int64_t watchId) {
	if (!m_impl || !m_impl->watcher || watchId <= 0) {
		return;
	}
	m_impl->watcher->removeWatch(static_cast<efsw::WatchID>(watchId));
	std::lock_guard<std::mutex> lock(m_impl->mutex);
	auto it = m_impl->watchRoots.find(watchId);
	if (it != m_impl->watchRoots.end()) {
		const std::string key =
#ifdef _WIN32
			toLowerAscii(it->second.canonicalRoot);
#else
			it->second.canonicalRoot;
#endif
		m_impl->watchedCanonicalKeys.erase(key);
		m_impl->watchRoots.erase(it);
	}
}

void FileWatcher::start() {
	if (!m_impl) {
		return;
	}
	if (!m_impl->watcher) {
		m_impl->listener->owner = m_impl.get();
		m_impl->watcher = std::make_unique<efsw::FileWatcher>();
	}
	{
		std::lock_guard<std::mutex> lock(m_impl->mutex);
		if (m_impl->running) {
			return;
		}
		m_impl->running = true;
	}
	m_impl->watcher->watch();
}

void FileWatcher::stop() {
	if (m_impl) {
		m_impl->shutdown();
	}
}

bool FileWatcher::isRunning() const {
	if (!m_impl) {
		return false;
	}
	std::lock_guard<std::mutex> lock(m_impl->mutex);
	return m_impl->running;
}

size_t FileWatcher::watchedDirCount() const {
	if (!m_impl) {
		return 0;
	}
	std::lock_guard<std::mutex> lock(m_impl->mutex);
	return m_impl->watchRoots.size();
}

std::vector<FileChangeEvent> FileWatcher::poll() {
	std::vector<FileChangeEvent> ready;
	if (!m_impl) {
		return ready;
	}

	const auto now = Clock::now();
	{
		std::lock_guard<std::mutex> lock(m_impl->mutex);
		for (auto it = m_impl->pending.begin(); it != m_impl->pending.end(); ) {
			if (now - it->second.lastTouched >= m_impl->debounce) {
				ready.push_back(std::move(it->second.event));
				it = m_impl->pending.erase(it);
			} else {
				++it;
			}
		}
	}

	std::sort(ready.begin(), ready.end(), [](const FileChangeEvent& a, const FileChangeEvent& b) {
		return a.fullPath < b.fullPath;
	});
	return ready;
}

} // namespace df3
