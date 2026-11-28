#include "common/mappedFile.h"

#include <limits>

#if KYTY_PLATFORM == KYTY_PLATFORM_WINDOWS
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h> // IWYU pragma: keep
#else
#include <fcntl.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <unistd.h>
#endif

namespace Common {

#if KYTY_PLATFORM == KYTY_PLATFORM_WINDOWS

bool MappedFile::Create(const std::filesystem::path& name, uint64_t size) {
	Close(0);
	if (size == 0) {
		return false;
	}
	HANDLE file = CreateFileW(name.c_str(), GENERIC_READ | GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS,
	                          FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) {
		return false;
	}
	HANDLE mapping =
	    CreateFileMappingW(file, nullptr, PAGE_READWRITE, static_cast<DWORD>(size >> 32u),
	                       static_cast<DWORD>(size & 0xffffffffu), nullptr);
	void* data = mapping != nullptr ? MapViewOfFile(mapping, FILE_MAP_WRITE, 0, 0, size) : nullptr;
	if (mapping != nullptr) {
		CloseHandle(mapping); // the view keeps the mapping until it is unmapped
	}
	if (data == nullptr) {
		CloseHandle(file);
		return false;
	}
	m_file = reinterpret_cast<intptr_t>(file);
	m_data = static_cast<uint8_t*>(data);
	m_size = size;
	return true;
}

bool MappedFile::Close(uint64_t final_size) {
	if (m_data == nullptr) {
		return false;
	}
	auto* file = reinterpret_cast<HANDLE>(m_file);
	bool  ok   = FlushViewOfFile(m_data, 0) != 0;
	ok         = UnmapViewOfFile(m_data) != 0 && ok;
	if (final_size < m_size) {
		LARGE_INTEGER end {};
		end.QuadPart = static_cast<LONGLONG>(final_size);
		ok = SetFilePointerEx(file, end, nullptr, FILE_BEGIN) != 0 && SetEndOfFile(file) != 0 && ok;
	}
	ok     = FlushFileBuffers(file) != 0 && ok;
	ok     = CloseHandle(file) != 0 && ok;
	m_file = 0;
	m_data = nullptr;
	m_size = 0;
	return ok;
}

bool ReadOnlyMappedFile::Open(const std::filesystem::path& name, uint64_t max_size) {
	Close();
	HANDLE file = CreateFileW(name.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING,
	                          FILE_ATTRIBUTE_NORMAL, nullptr);
	if (file == INVALID_HANDLE_VALUE) return false;
	LARGE_INTEGER size {};
	if (!GetFileSizeEx(file, &size) || size.QuadPart <= 0 || uint64_t(size.QuadPart) > max_size ||
	    uint64_t(size.QuadPart) > std::numeric_limits<size_t>::max()) {
		CloseHandle(file);
		return false;
	}
	HANDLE      mapping = CreateFileMappingW(file, nullptr, PAGE_READONLY, 0, 0, nullptr);
	const void* data    = mapping ? MapViewOfFile(mapping, FILE_MAP_READ, 0, 0, 0) : nullptr;
	if (mapping) CloseHandle(mapping);
	if (!data) {
		CloseHandle(file);
		return false;
	}
	m_file = reinterpret_cast<intptr_t>(file);
	m_data = static_cast<const uint8_t*>(data);
	m_size = uint64_t(size.QuadPart);
	return true;
}
void ReadOnlyMappedFile::Close() {
	if (!m_data) return;
	UnmapViewOfFile(m_data);
	CloseHandle(reinterpret_cast<HANDLE>(m_file));
	m_file = 0;
	m_data = nullptr;
	m_size = 0;
}

#else

bool MappedFile::Create(const std::filesystem::path& name, uint64_t size) {
	Close(0);
	if (size == 0) {
		return false;
	}
	const int file = open(name.c_str(), O_RDWR | O_CREAT | O_TRUNC, 0644);
	if (file < 0) {
		return false;
	}
	void* data = ftruncate(file, static_cast<off_t>(size)) == 0
	                 ? mmap(nullptr, size, PROT_READ | PROT_WRITE, MAP_SHARED, file, 0)
	                 : MAP_FAILED;
	if (data == MAP_FAILED) {
		close(file);
		return false;
	}
	m_file = file;
	m_data = static_cast<uint8_t*>(data);
	m_size = size;
	return true;
}

bool MappedFile::Close(uint64_t final_size) {
	if (m_data == nullptr) {
		return false;
	}
	const int file = static_cast<int>(m_file);
	bool      ok   = msync(m_data, m_size, MS_SYNC) == 0;
	ok             = munmap(m_data, m_size) == 0 && ok;
	if (final_size < m_size) {
		ok = ftruncate(file, static_cast<off_t>(final_size)) == 0 && ok;
	}
	ok     = fsync(file) == 0 && ok;
	ok     = close(file) == 0 && ok;
	m_file = 0;
	m_data = nullptr;
	m_size = 0;
	return ok;
}

bool ReadOnlyMappedFile::Open(const std::filesystem::path& name, uint64_t max_size) {
	Close();
	const int file = open(name.c_str(), O_RDONLY | O_CLOEXEC);
	if (file < 0) return false;
	struct stat info {};
	if (fstat(file, &info) != 0 || !S_ISREG(info.st_mode) || info.st_size <= 0 ||
	    uint64_t(info.st_size) > max_size ||
	    uint64_t(info.st_size) > std::numeric_limits<size_t>::max()) {
		close(file);
		return false;
	}
	const void* data = mmap(nullptr, size_t(info.st_size), PROT_READ, MAP_PRIVATE, file, 0);
	if (data == MAP_FAILED) {
		close(file);
		return false;
	}
	m_file = file;
	m_data = static_cast<const uint8_t*>(data);
	m_size = uint64_t(info.st_size);
	return true;
}
void ReadOnlyMappedFile::Close() {
	if (!m_data) return;
	munmap(const_cast<uint8_t*>(m_data), size_t(m_size));
	close(static_cast<int>(m_file));
	m_file = 0;
	m_data = nullptr;
	m_size = 0;
}

#endif

} // namespace Common
