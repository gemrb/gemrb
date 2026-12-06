// SPDX-FileCopyrightText: 2003 Contributors to the GemRB project <https://gemrb.org>
//
// SPDX-License-Identifier: GPL-2.0-or-later

// VFS.cpp : functions to access filesystem in os-independent way
// and POSIX-like compatibility layer for win

#include "System/VFS.h"

#include "Interface.h"

#include "Logging/Logging.h"
#include "Strings/UTF8Comparison.h"

#include <cerrno>
#include <cstring>
#include <sys/stat.h>

#ifdef WIN32
	// that's a workaround to live with `NOUSER` in `win32def.h`
	#define LPMSG void*
	#include <Shlwapi.h>
	// there is a macro in shlwapi.h that turns `PathAppendW` into `PathAppend`
	#undef PathAppend
#else
	#include <dirent.h>
#endif

#ifdef HAVE_MMAP
	#include <sys/mman.h>
#endif

#ifdef __APPLE__
	// for getting resources inside the bundle
	#include <CoreFoundation/CFBundle.h>
#endif

#ifndef S_ISDIR
	#define S_ISDIR(mode) (((mode) & S_IFMT) == S_IFDIR)
#endif

#ifndef S_ISREG
	#define S_ISREG(mode) (((mode) & S_IFMT) == S_IFREG)
#endif

#ifdef AMIGA
int access(const char* path, int amode);
#endif

#ifdef WIN32

	#include <array>

using namespace GemRB;

struct dirent {
	dirent()
		: buffer(_MAX_PATH, '\0'), d_name(const_cast<char*>(buffer.data())) {}

	std::string buffer;
	char* d_name;

	dirent& operator=(std::string&& entryName)
	{
		auto cutOff = std::min(entryName.length(), static_cast<size_t>(_MAX_PATH - 1));
		buffer = std::move(entryName);
		buffer.resize(_MAX_PATH);
		buffer[cutOff] = 0;
		d_name = const_cast<char*>(buffer.data());

		return *this;
	}
};

struct DIR {
	DIR() = default;
	~DIR()
	{
		_findclose(hFile);
	}

	std::wstring path;
	bool is_first = true;
	struct _wfinddata_t c_file;
	intptr_t hFile = 0;
	dirent entry;
};

static DIR* opendir(const char* filename)
{
	auto dir = new DIR {};

	// consider $PATH\\*.*\0 for _wfindfirst
	if (strlen(filename) > _MAX_PATH - 5) {
		return nullptr;
	}

	auto buffer = StringFromUtf8(filename);
	buffer.resize(_MAX_PATH);
	dir->path = fmt::format(L"{}\\*.*", reinterpret_cast<const wchar_t*>(buffer.c_str()));

	return dir;
}

static dirent* readdir(DIR* dir)
{
	struct _wfinddata_t c_file;

	if (dir->is_first) {
		dir->is_first = false;
		dir->hFile = _wfindfirst(dir->path.data(), &c_file);
		if (dir->hFile == -1L)
			return nullptr;
	} else {
		if (_wfindnext(dir->hFile, &c_file) != 0) {
			return nullptr;
		}
	}

	char16_t* c = reinterpret_cast<char16_t*>(c_file.name);
	size_t n = 0;
	for (; n < _MAX_PATH && *c != u'\0'; ++c, ++n) {}

	dir->entry = RecodedStringFromWideStringBytes(reinterpret_cast<char16_t*>(c_file.name), n * 2, "UTF-8");

	return &dir->entry;
}

static void closedir(DIR* dir)
{
	delete dir;
}

#endif // WIN32

namespace GemRB {
#if __APPLE__
//bundle path functions
path_t BundlePath(BundleDirectory dir)
{
	CFBundleRef mainBundle = CFBundleGetMainBundle();
	CFURLRef bundleDirURL = nullptr;
	switch (dir) {
		case RESOURCES:
			bundleDirURL = CFBundleCopyResourcesDirectoryURL(mainBundle);
			break;
		case PLUGINS:
			// undefined on iOS!
			bundleDirURL = CFBundleCopyBuiltInPlugInsURL(mainBundle);
			break;
		case BUNDLE:
		default:
			// get the bundle directory itself by default
			bundleDirURL = CFBundleCopyBundleURL(mainBundle);
			break;
	}

	path_t outPath;
	if (bundleDirURL) {
		CFURLRef absoluteURL = CFURLCopyAbsoluteURL(bundleDirURL);
		CFRelease(bundleDirURL);
		CFStringRef bundleDirPath = CFURLCopyFileSystemPath(absoluteURL, kCFURLPOSIXPathStyle);
		CFRelease(absoluteURL);
		outPath = CFStringGetCStringPtr(bundleDirPath, kCFStringEncodingUTF8);
		CFRelease(bundleDirPath);
	}
	return outPath;
}
#endif

/** Returns true if path is an existing directory */
static bool DirExists(StringView path)
{
	// 'path' may be in the middle of a string
	// so we cheat to avoid copying, we will change it back
	char term = '\0';
	char* end = const_cast<char*>(path.end());
	std::swap(*end, term); // use swap because end may be a delimiter or a terminator

#ifdef WIN32
	auto buffer = StringFromUtf8(path.c_str());
	auto wideChars = reinterpret_cast<const wchar_t*>(buffer.c_str());

	// `stat` does not work reliably with non-ASCII names
	if (!PathFileExists(wideChars)) {
		return false;
	}

	bool ret = (GetFileAttributes(wideChars) & FILE_ATTRIBUTE_DIRECTORY) > 0;
#else
	struct stat buf;
	buf.st_mode = 0;
	bool ret = stat(path.c_str(), &buf) == 0 && S_ISDIR(buf.st_mode);
	std::swap(*end, term);
#endif

	return ret;
}

bool DirExists(const path_t& path)
{
	return DirExists(StringView(path));
}

/** Returns true if path is an existing file */
bool FileExists(const path_t& path)
{
#ifdef WIN32
	auto buffer = StringFromUtf8(path.c_str());
	auto wideChars = reinterpret_cast<const wchar_t*>(buffer.c_str());

	// `stat` does not work reliably with non-ASCII names
	if (!PathFileExists(wideChars)) {
		return false;
	}

	if (GetFileAttributes(wideChars) & FILE_ATTRIBUTE_DIRECTORY) {
		return false;
	}
#else
	struct stat buf;
	buf.st_mode = 0;

	if (stat(path.c_str(), &buf) < 0) {
		return false;
	}
	if (!S_ISREG(buf.st_mode)) {
		return false;
	}
#endif

	return true;
}

std::tm* FileModificationTime(const path_t& path)
{
#ifdef WIN32
	static std::tm timestamp;

	auto buffer = StringFromUtf8(path.c_str());
	auto wideChars = reinterpret_cast<const wchar_t*>(buffer.c_str());

	auto file =
		CreateFile(
			wideChars,
			GENERIC_READ,
			FILE_SHARE_READ | FILE_SHARE_WRITE | FILE_SHARE_DELETE,
			nullptr,
			OPEN_EXISTING,
			FILE_ATTRIBUTE_NORMAL,
			nullptr);

	if (file == INVALID_HANDLE_VALUE) {
		return nullptr;
	}

	FILETIME moditicationTime;
	auto result = GetFileTime(file, nullptr, nullptr, &moditicationTime);
	CloseHandle(file);
	if (result == 0) {
		return nullptr;
	}

	SYSTEMTIME systemTime, localTime;
	FileTimeToSystemTime(&moditicationTime, &systemTime);
	SystemTimeToTzSpecificLocalTime(nullptr, &systemTime, &localTime);

	timestamp.tm_sec = localTime.wSecond;
	timestamp.tm_min = localTime.wMinute;
	timestamp.tm_hour = localTime.wHour;
	timestamp.tm_wday = localTime.wDayOfWeek;
	timestamp.tm_mday = localTime.wDay;
	timestamp.tm_mon = localTime.wMonth - 1;
	timestamp.tm_year = localTime.wYear - 1900;

	return &timestamp;
#else
	struct stat statStruct;
	memset(&statStruct, 0, sizeof(statStruct));

	if (stat(path.c_str(), &statStruct)) {
		return nullptr;
	} else {
		return std::localtime(&statStruct.st_mtime);
	}
#endif
}

void PathAppend(path_t& target, const path_t& name)
{
#ifdef AMIGA
	AmigaPathAppend(target, name);
	return;
#endif

	if (name.empty()) {
		return;
	}

	if (!target.empty() && target.back() != PathDelimiter && *name.begin() != PathDelimiter) {
		target.push_back(PathDelimiter);
	}

	target.append(name.begin(), name.end());
}

static bool FindMatchInDir(const char* dir, MutableStringView item)
{
	// this is specifically designed over a UTF-8 default, so most things except Win
	bool multibyteCheck =
		std::any_of(item.begin(), item.end(), [](char c) { return c < 0; });

	for (DirectoryIterator dirit(dir); dirit; ++dirit) {
		const path_t& name = dirit.GetName();
		bool equal =
			multibyteCheck ? UTF8_stricmp(name.c_str(), item.c_str()) : stricmp(name.c_str(), item.c_str()) == 0;

		if (equal) {
			std::copy(name.begin(), name.end(), item.begin());
			return true;
		}
	}

	return false;
}

static void ResolveCase(MutableStringView path, size_t itempos)
{
	if (!DirExists(StringView(path.c_str(), itempos))) {
		return;
	}

	size_t next = FindFirstOf(path, SPathDelimiter, itempos);
	if (next == MutableStringView::npos) {
		next = path.length();
	}

	char* nextDelim = &path[next];
	*nextDelim = '\0';

	bool found = access(path.c_str(), F_OK) == 0;
	if (!found) {
		// Exact match not found, so try to search for Filename
		// with different case
		char* curDelim = &path[itempos - 1];
		*curDelim = '\0';

		found = FindMatchInDir(path.c_str(), MutableStringView { path.c_str(), itempos, path.length() });
		*curDelim = PathDelimiter;
	}

	if (next < path.length()) {
		*nextDelim = PathDelimiter;
		if (found) return ResolveCase(path, next + 1);
	}
}

path_t& ResolveCase(path_t& filePath)
{
	// TODO: we should make this a build time option, it applies to mac and numerous other platforms too
#ifdef WIN32 // windows is case insensitive by default
	if (!core || !core->config.CaseSensitive) {
#else
	if (core && !core->config.CaseSensitive) {
#endif
		return filePath;
	}

	// First test if there's a Filename with exactly same name
	// and if yes, return it and do not search in the Dir
	if (!access(filePath.c_str(), F_OK)) {
		return filePath;
	}

	size_t nextItem = filePath.find_first_of(PathDelimiter, 1);
	if (nextItem != path_t::npos) {
		MutableStringView msv(filePath);
		ResolveCase(msv, nextItem);
	} else if (!DirExists(filePath)) { // filePath is a single component
		// FIXME: we ignore the return value, so this looks like a noop
#ifdef AMIGA
		FindMatchInDir("", MutableStringView { filePath });
#else
		FindMatchInDir(".", MutableStringView { filePath });
#endif
	}

	return filePath;
}

path_t& FixPath(path_t& path)
{
#ifdef AMIGA
	return AmigaFixPath(path);
#endif

	if (path.empty()) {
		return path;
	}

	size_t count = 0;
	size_t last = path.find_first_of(PathDelimiter, 0);
	size_t cur = 0;
	while ((cur = path.find_first_of(PathDelimiter, last + 1)) != path_t::npos) {
		if (cur - last == 1) {
			// two or more neighboring delimiters
			size_t next = path.find_first_not_of(PathDelimiter, last);
			if (next == path_t::npos) {
				// truncate the rest
				path.resize(last);
				break;
			}
			std::copy(path.begin() + next, path.end(), &path[cur]);
			count += next - last - 1;
		} else {
			last = cur;
		}
	}

	if (count) {
		path.erase(path.length() - count);
	}

	if (path.back() == PathDelimiter) {
		path.pop_back();
	}

	return ResolveCase(path);
}

path_t& ResolveFilePath(path_t& filePath)
{
#ifndef WIN32
	if (filePath[0] == '~') {
		path_t home = HomePath();
		if (home.length()) {
			PathAppend(home, filePath.substr(1));
			filePath.swap(home);
		}
	}
#endif

	return FixPath(filePath);
}

path_t ExtractFileFromPath(const path_t& fullPath)
{
	size_t pos = fullPath.find_last_of(PathDelimiter);
	if (pos != path_t::npos)
		return fullPath.substr(pos + 1);
	else if ((pos = fullPath.find_last_of(PathListSeparator)) != path_t::npos)
		return fullPath.substr(pos + 1);
	else
		return fullPath;
}

static bool MakeDirectory(StringView path)
{
	// 'path' may be in the middle of a string
	// so we cheat to avoid copying, we will change it back
	char term = '\0';
	char* end = const_cast<char*>(path.end());
	std::swap(*end, term); // use swap because end may be a delimiter or a terminator
#ifdef WIN32
	auto widePath = StringFromUtf8(path);

	bool ret = _wmkdir(reinterpret_cast<const wchar_t*>(widePath.c_str())) == 0 || errno == EEXIST;
#else
	bool ret = mkdir(path.c_str(), S_IRWXU) == 0 || errno == EEXIST;
#endif

	std::swap(*end, term);
	return ret;
}

bool MakeDirectory(const path_t& path)
{
	return MakeDirectory(StringView(path));
}

bool MakeDirectories(const path_t& path)
{
	auto parts = Explode<path_t, StringView>(path, PathDelimiter);
	const char* begin = path.data();

	for (const auto& part : parts) {
		if (part.empty()) continue;
#ifdef WIN32
		// a drive can't be created: _wmkdir("C:") fails with EACCES on the system drive
		if (part.begin() == begin && part.length() == 2 && part[1] == ':') continue;
#endif

		const char* end = part.begin() + part.length();
		if (!MakeDirectory(StringView(begin, end - begin))) {
			return false;
		}
	}

	return true;
}

void DelTree(const path_t& path, bool onlySave)
{
	if (path.empty()) return; // don't delete the root filesystem :)

	DirectoryIterator dir(path);
	dir.SetFlags(DirectoryIterator::Files);
	if (!dir) {
		return;
	}
	do {
		const path_t& name = dir.GetName();
		if (!onlySave || core->SavedExtension(name)) {
			path_t dtmp = dir.GetFullPath();
			UnlinkFile(dtmp);
		}
	} while (++dir);
}

GEM_EXPORT path_t HomePath()
{
#ifdef AMIGA
	return "";
#endif

	const char* home = getenv("HOME");
	if (home) {
		return home;
	}
#ifdef WIN32
	else {
		// if home is null check HOMEDRIVE + HOMEPATH
		const char* homedrive = getenv("HOMEDRIVE");
		home = getenv("HOMEPATH");

		if (home) {
			path_t outPath;
			if (homedrive) {
				outPath = homedrive;
			}
			PathAppend(outPath, home);
			return outPath;
		}
	}
#endif
	return "";
}

path_t UserProfilePath()
{
	path_t outPath = HomePath();
	if (outPath.empty()) {
		return "";
	}

#ifdef WIN32
	PathAppend(outPath, "Documents");
#elif __APPLE__
	// same path as windows unless it was installed via the app store
	path_t appStorePath;
	std::array<path_t, 4> appList { "com.beamdog.baldursgateenhancededition", "com.beamdog.baldursgateIIenhancededition", "com.overhaulgames.iwdee-macos", "com.beamdog.planescapetormentenhancededition" };
	for (path_t& app : appList) {
		appStorePath = PathJoin(outPath, "Library", "Containers", app, "Data", "Documents");
		if (DirExists(appStorePath)) {
			outPath = appStorePath;
			break;
		}
		appStorePath = "";
	}

	if (appStorePath == "") {
		PathAppend(outPath, "Documents");
	}
#elif ANDROID
	outPath = ""; // fix this if the port ever gets updated
#else
	// try XDG_DATA_HOME, with the standard fallback of ~/.local/share/gemrb
	const char* home = getenv("XDG_DATA_HOME");
	if (home) {
		outPath = home;
	} else {
		outPath = PathJoin(outPath, ".local", "share");
	}
#endif
	return outPath;
}

path_t GemDataPath()
{
	// check env var; used by the Android wrapper
#ifdef HAVE_SETENV
	const char* dataDir = getenv("GEMRB_DATA");
	if (dataDir) {
		return dataDir;
	}
#endif

	path_t outPath;
	// apple bundle, build time supplied directory or home and then cwd fallback
#ifdef __APPLE__
	outPath = BundlePath(RESOURCES);
#elif defined(DATA_DIR)
	outPath = DATA_DIR;
#else
	outPath = HomePath();
	if (!outPath.empty()) {
		PathAppend(outPath, PACKAGE);
	} else {
	#ifdef AMIGA
		// AmigaOS uses local paths; an empty path means the current location
		outPath.clear();
	#else
		outPath = path_t(".") + SPathDelimiter;
	#endif
	}
#endif

	return outPath;
}

path_t BinaryPath()
{
	return core->config.AbsoluteGemRBPath;
}

#ifdef WIN32

void* readonly_mmap(void* fd)
{
	HANDLE mappingHandle =
		CreateFileMapping(
			static_cast<HANDLE>(fd),
			nullptr,
			PAGE_READONLY,
			0,
			0,
			nullptr);

	if (mappingHandle == nullptr) {
		return nullptr;
	}

	void* start = MapViewOfFile(mappingHandle, FILE_MAP_READ, 0, 0, 0);
	CloseHandle(mappingHandle);

	return start;
}

void munmap(void* start, size_t)
{
	UnmapViewOfFile(start);
}

#elif defined(HAVE_MMAP)

void* readonly_mmap(void* vfd)
{
	int fd = fileno(static_cast<FILE*>(vfd));
	struct stat statData;
	int ret = fstat(fd, &statData);
	assert(ret != -1);

	return mmap(nullptr, statData.st_size, PROT_READ, MAP_PRIVATE, fd, 0);
}

#endif

bool UnlinkFile(const path_t& path)
{
#ifdef WIN32
	auto widePath = StringFromUtf8(path);
	return _wunlink(reinterpret_cast<const wchar_t*>(widePath.c_str())) == 0 || errno == ENOENT;
#else
	return unlink(path.c_str()) == 0 || errno == ENOENT;
#endif
}

bool RemoveDirectory(const path_t& path)
{
#ifdef WIN32
	auto widePath = StringFromUtf8(path);
	return _wrmdir(reinterpret_cast<const wchar_t*>(widePath.c_str())) == 0 || errno == ENOENT;
#else
	return rmdir(path.c_str()) == 0 || errno == ENOENT;
#endif
}

DirectoryIterator::DirectoryIterator(path_t path)
	: Path(std::move(FixPath(path)))
{
	SetFlags(Files | Directories);
	Rewind();
}

DirectoryIterator::DirectoryIterator(DirectoryIterator&& other) noexcept
{
	predicate = std::move(other.predicate);

	Directory = std::move(other.Directory);
	other.Directory = nullptr;

	Entry = std::move(other.Entry);
	other.Entry = nullptr;

	Path = std::move(other.Path);
	entrySkipFlags = std::move(other.entrySkipFlags);
}

DirectoryIterator::~DirectoryIterator()
{
	if (Directory)
		closedir(static_cast<DIR*>(Directory));
}

void DirectoryIterator::SetFlags(int flags, bool reset)
{
	// store the inverse
	entrySkipFlags = Flags(~flags);
	if (reset) Rewind();
}

void DirectoryIterator::SetFilterPredicate(FileFilterPredicate p, bool chain)
{
	if (chain && predicate) {
		predicate = std::make_shared<AndPredicate<path_t>>(predicate, p);
	} else {
		predicate = std::move(p);
	}
	Rewind();
}

bool DirectoryIterator::IsDirectory()
{
	return DirExists(GetFullPath());
}

path_t DirectoryIterator::GetName()
{
	if (Entry == nullptr) return "";
	return static_cast<dirent*>(Entry)->d_name;
}

path_t DirectoryIterator::GetFullPath()
{
	if (Entry) {
		return PathJoin<false>(Path, static_cast<dirent*>(Entry)->d_name);
	} else {
		return Path;
	}
}

DirectoryIterator& DirectoryIterator::operator++()
{
	bool cont = false;
	do {
		errno = 0;
		Entry = readdir(static_cast<DIR*>(Directory));
		cont = false;
		if (Entry) {
			const path_t& name = GetName();

			if (entrySkipFlags & Directories) {
				cont = IsDirectory();
			}
			if (cont == false && entrySkipFlags & Files) {
				cont = !IsDirectory();
			}
			if (cont == false && entrySkipFlags & Hidden) {
				cont = name[0] == '.';
			}
			if (cont == false && predicate) {
				cont = !predicate->operator()(name);
			}
		} else if (errno) {
			//Log(WARNING, "DirectoryIterator", "Cannot readdir: {}\nError: {}", Path, strerror(errno));
		}
	} while (cont);

	return *this;
}

DirectoryIterator& DirectoryIterator::operator=(DirectoryIterator&& other) noexcept
{
	if (this == &other) return *this;

	predicate = std::exchange(other.predicate, nullptr);
	Directory = std::exchange(other.Directory, nullptr);
	Entry = std::exchange(other.Entry, nullptr);
	Path = std::exchange(other.Path, "");
	entrySkipFlags = std::exchange(other.entrySkipFlags, Files);

	return *this;
}

void DirectoryIterator::Rewind()
{
	if (Directory)
		closedir(static_cast<DIR*>(Directory));
	Directory = opendir(Path.c_str());
#ifdef AMIGA
	if (Directory == nullptr) {
		path_t fixedPath = Path;
		FixPath(fixedPath);
		Directory = opendir(fixedPath.c_str());
	}
#endif
	if (Directory == nullptr) {
		Entry = nullptr;
		//Log(WARNING, "DirectoryIterator", "Cannot open directory: {}\nError: {}", Path, strerror(errno));
	} else {
		this->operator++();
	}
}

}
