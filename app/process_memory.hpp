// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <cstddef>
#include <cstdio>
#include <string>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#include <windows.h>
#include <psapi.h>
#elif defined(__APPLE__)
#include <mach/mach.h>
#include <mach/task_info.h>
#else
#include <unistd.h>
#include <fstream>
#endif

namespace csolve::app {

// Current resident memory (working set) of this process, in bytes, or 0 if the
// value cannot be queried. This is the figure an OS task manager shows as
// "Memory" and roughly matches `ru_maxrss`/RSS semantics.
inline std::size_t processMemoryBytes() {
#if defined(_WIN32)
  PROCESS_MEMORY_COUNTERS pmc{};
  if (GetProcessMemoryInfo(GetCurrentProcess(), &pmc, sizeof(pmc)) != 0)
    return static_cast<std::size_t>(pmc.WorkingSetSize);
  return 0;
#elif defined(__APPLE__)
  mach_task_basic_info info{};
  mach_msg_type_number_t count = MACH_TASK_BASIC_INFO_COUNT;
  if (task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                reinterpret_cast<task_info_t>(&info), &count) == KERN_SUCCESS)
    return static_cast<std::size_t>(info.resident_size);
  return 0;
#else
  std::ifstream in("/proc/self/statm");
  unsigned long total_pages = 0, resident_pages = 0;
  if (in >> total_pages >> resident_pages) {
    const long page = sysconf(_SC_PAGESIZE);
    if (page > 0)
      return static_cast<std::size_t>(resident_pages) *
             static_cast<std::size_t>(page);
  }
  return 0;
#endif
}

// Human-readable byte count, e.g. "512 КБ", "84.3 МБ", "1.42 ГБ".
inline std::string formatMemoryBytes(std::size_t bytes) {
  char buf[32];
  const double kb = 1024.0;
  const double mb = kb * 1024.0;
  const double gb = mb * 1024.0;
  const double b = static_cast<double>(bytes);
  if (b >= gb) {
    std::snprintf(buf, sizeof(buf), "%.2f ГБ", b / gb);
  } else if (b >= mb) {
    std::snprintf(buf, sizeof(buf), "%.1f МБ", b / mb);
  } else if (b >= kb) {
    std::snprintf(buf, sizeof(buf), "%.0f КБ", b / kb);
  } else {
    std::snprintf(buf, sizeof(buf), "%llu Б",
                  static_cast<unsigned long long>(bytes));
  }
  return buf;
}

}  // namespace csolve::app
