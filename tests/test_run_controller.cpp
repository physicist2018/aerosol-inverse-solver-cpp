// SPDX-License-Identifier: GPL-3.0-or-later
// Plan §7.2: pin RunController's log buffer to its expected contract. The
// buffer is what backs /api/log?since=N and the seq watermark, so even a
// cosmetic drift would shift the byte stream the web UI sees.

#include "test_util.hpp"

#include <algorithm>
#include <cstddef>
#include <limits>
#include <string>
#include <thread>
#include <vector>

#include "csolve/app/run_controller.hpp"

using csolve::app::kLogCapacity;
using csolve::app::LogBuffer;
using csolve::app::LogLine;

TEST(LogBufferAppendAssignsSequence) {
  LogBuffer buf;
  buf.append("first", false);
  buf.append("second", true);
  buf.append("third", false);
  const auto all = buf.peekSince(0);
  CHECK(all.size() == 3);
  CHECK(all[0].text == "first");
  CHECK(all[0].warning == false);
  CHECK(all[1].text == "second");
  CHECK(all[1].warning == true);
  CHECK(all[2].text == "third");
  CHECK(all[0].seq + 1 == all[1].seq);
  CHECK(all[1].seq + 1 == all[2].seq);
}

TEST(LogBufferTakeSinceDrains) {
  LogBuffer buf;
  buf.append("a", false);
  buf.append("b", false);
  buf.append("c", false);
  const auto middle = buf.takeSince(1);
  CHECK(middle.size() == 2);
  CHECK(middle.front().text == "b");
  // After draining seq=1..3 should be empty; peekSince(99) returns nothing.
  CHECK(buf.peekSince(99).empty());
  CHECK(buf.totalLines() == 3);
}

TEST(LogBufferCapacityEvictsOldest) {
  LogBuffer buf;
  for (std::size_t i = 0; i < kLogCapacity + 25; ++i) {
    buf.append("line-" + std::to_string(i), false);
  }
  // The buffer must drop the oldest entries so its size never exceeds the
  // cap, and the surviving entries carry the late seq numbers.
  const auto kept = buf.peekSince(0);
  CHECK(kept.size() == kLogCapacity);
  CHECK(kept.front().seq == 25);
  CHECK(kept.back().seq == kLogCapacity + 24);
}

TEST(LogBufferAppendTextSplitsOnNewline) {
  LogBuffer buf;
  buf.appendText("alpha\nbeta\ngamma\n", false);
  const auto all = buf.peekSince(0);
  CHECK(all.size() == 3);
  CHECK(all[0].text == "alpha");
  CHECK(all[1].text == "beta");
  CHECK(all[2].text == "gamma");
}

TEST(LogBufferJoinedFiltersBySeverity) {
  LogBuffer buf;
  buf.append("note-1", false);
  buf.append("warn-1", true);
  buf.append("note-2", false);
  CHECK(buf.joined(false) == "note-1\nnote-2\n");
  CHECK(buf.joined(true) == "warn-1\n");
}

TEST(LogBufferClearAdvancesBase) {
  LogBuffer buf;
  buf.append("a", false);
  buf.append("b", false);
  buf.clear();
  // total must not reset; peekSince(0) sees the new lines we add afterwards.
  CHECK(buf.totalLines() == 2);
  CHECK(buf.peekSince(0).empty());
  buf.append("c", false);
  const auto after = buf.peekSince(0);
  CHECK(after.size() == 1);
  CHECK(after[0].seq == 2);
  CHECK(after[0].text == "c");
}

TEST(LogBufferConcurrentAppendsKeepSeqMonotone) {
  LogBuffer buf;
  constexpr int kThreads = 4;
  constexpr int kPerThread = 200;
  std::vector<std::thread> threads;
  threads.reserve(kThreads);
  for (int t = 0; t < kThreads; ++t) {
    threads.emplace_back([&buf, t] {
      for (int i = 0; i < kPerThread; ++i)
        buf.append("t" + std::to_string(t) + "-" + std::to_string(i), false);
    });
  }
  for (auto& th : threads) th.join();
  CHECK(buf.totalLines() == static_cast<std::size_t>(kThreads * kPerThread));
  // The surviving window (after eviction) must still be strictly increasing
  // in seq; this catches the "++total races with ++total" regression.
  const auto kept = buf.peekSince(0);
  for (std::size_t i = 1; i < kept.size(); ++i)
    CHECK(kept[i - 1].seq < kept[i].seq);
}
