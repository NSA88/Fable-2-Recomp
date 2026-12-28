// Synthetic test for the input device refresh ordering policy
// (thirdparty/rexglue-sdk/src/input/device_refresh.h). No device or window.
#include <string>
#include <vector>

#include <rex/input/device.h>

#include "catch_amalgamated.hpp"
#include "src/input/device_refresh.h"

namespace {

using rex::input::DeviceInfo;
using rex::input::detail::kSyntheticOrdinal;
using rex::input::detail::AssignDeviceOrdinals;
using rex::input::detail::RefreshResult;

DeviceInfo Pad(uint64_t id, const char* name = "pad") {
  DeviceInfo info;
  info.id = static_cast<rex::input::DeviceId>(id);
  info.name = name;
  info.synthetic = false;
  return info;
}

DeviceInfo Synthetic(uint64_t id, const char* name = "keyboard") {
  DeviceInfo info;
  info.id = static_cast<rex::input::DeviceId>(id);
  info.name = name;
  info.synthetic = true;
  return info;
}

std::vector<DeviceInfo> Refresh(const std::vector<DeviceInfo>& current,
                                std::vector<DeviceInfo> seen,
                                RefreshResult* result_out = nullptr,
                                std::vector<uint8_t>* fresh = nullptr,
                                std::vector<size_t>* order = nullptr) {
  std::vector<uint8_t> local_fresh;
  std::vector<size_t> local_order;
  const RefreshResult result =
      AssignDeviceOrdinals(current, seen, fresh ? *fresh : local_fresh, order ? *order : local_order);
  if (result_out) {
    *result_out = result;
  }
  if (!result.needs_rebuild) {
    for (size_t i = 0; i < seen.size(); ++i) {
      CHECK(seen[i].ordinal == current[i].ordinal);
    }
    return seen;
  }
  std::vector<DeviceInfo> rebuilt;
  for (size_t i : (order ? *order : local_order)) {
    rebuilt.push_back(seen[i]);
  }
  return rebuilt;
}

}  // namespace

TEST_CASE("input refresh carries ordinals and keeps the order stable") {
  SECTION("first refresh assigns physical pads from zero and parks synthetic devices last") {
    RefreshResult result;
    const auto devices = Refresh({}, {Synthetic(100), Pad(10), Pad(20)}, &result);
    CHECK(result.membership_changed);
    CHECK_FALSE(result.removed);
    CHECK(result.needs_rebuild);
    REQUIRE(devices.size() == 3);
    CHECK(devices[0].id == static_cast<rex::input::DeviceId>(10));
    CHECK(devices[0].ordinal == 0);
    CHECK(devices[1].id == static_cast<rex::input::DeviceId>(20));
    CHECK(devices[1].ordinal == 1);
    CHECK(devices[2].id == static_cast<rex::input::DeviceId>(100));
    CHECK(devices[2].ordinal == kSyntheticOrdinal);
    CHECK(devices[2].synthetic);
  }

  SECTION("an unchanged device set is not rebuilt or reordered") {
    std::vector<DeviceInfo> current = {Pad(10), Pad(20), Synthetic(100)};
    current[0].ordinal = 0;
    current[1].ordinal = 1;
    current[2].ordinal = kSyntheticOrdinal;
    RefreshResult result;
    const auto devices = Refresh(current, {Pad(10), Pad(20), Synthetic(100)}, &result);
    CHECK_FALSE(result.membership_changed);
    CHECK_FALSE(result.removed);
    CHECK_FALSE(result.needs_rebuild);
    REQUIRE(devices.size() == 3);
    CHECK(devices[0].ordinal == 0);
    CHECK(devices[1].ordinal == 1);
    CHECK(devices[2].ordinal == kSyntheticOrdinal);
  }

  SECTION("unplugging one pad does not promote another pad's ordinal") {
    std::vector<DeviceInfo> current = {Pad(10), Pad(20), Synthetic(100)};
    current[0].ordinal = 0;
    current[1].ordinal = 1;
    current[2].ordinal = kSyntheticOrdinal;
    RefreshResult result;
    const auto devices = Refresh(current, {Pad(20), Synthetic(100)}, &result);
    CHECK(result.membership_changed);
    CHECK(result.removed);
    CHECK(result.needs_rebuild);
    REQUIRE(devices.size() == 2);
    CHECK(devices[0].id == static_cast<rex::input::DeviceId>(20));
    CHECK(devices[0].ordinal == 1);
    CHECK(devices[1].id == static_cast<rex::input::DeviceId>(100));
    CHECK(devices[1].ordinal == kSyntheticOrdinal);
  }

  SECTION("a new pad takes the lowest free ordinal regardless of enumeration order") {
    std::vector<DeviceInfo> current = {Pad(10), Pad(20), Synthetic(100)};
    current[0].ordinal = 0;
    current[1].ordinal = 1;
    current[2].ordinal = kSyntheticOrdinal;
    RefreshResult result;
    const auto devices =
        Refresh(current, {Synthetic(100), Pad(30), Pad(20), Pad(10)}, &result);
    CHECK(result.membership_changed);
    CHECK_FALSE(result.removed);
    CHECK(result.needs_rebuild);
    REQUIRE(devices.size() == 4);
    CHECK(devices[0].id == static_cast<rex::input::DeviceId>(10));
    CHECK(devices[0].ordinal == 0);
    CHECK(devices[1].id == static_cast<rex::input::DeviceId>(20));
    CHECK(devices[1].ordinal == 1);
    CHECK(devices[2].id == static_cast<rex::input::DeviceId>(30));
    CHECK(devices[2].ordinal == 2);
    CHECK(devices[3].id == static_cast<rex::input::DeviceId>(100));
    CHECK(devices[3].ordinal == kSyntheticOrdinal);
  }

  SECTION("a reconnected pad reuses the lowest free ordinal") {
    std::vector<DeviceInfo> current = {Pad(10), Pad(20), Synthetic(100)};
    current[0].ordinal = 0;
    current[1].ordinal = 1;
    current[2].ordinal = kSyntheticOrdinal;
    RefreshResult result;
    const auto devices = Refresh(current, {Pad(20), Pad(40), Synthetic(100)}, &result);
    CHECK(result.membership_changed);
    CHECK(result.removed);
    REQUIRE(devices.size() == 3);
    CHECK(devices[0].id == static_cast<rex::input::DeviceId>(40));
    CHECK(devices[0].ordinal == 0);
    CHECK(devices[1].id == static_cast<rex::input::DeviceId>(20));
    CHECK(devices[1].ordinal == 1);
  }

  SECTION("reordered synthetic devices rebuild without reporting a membership change") {
    std::vector<DeviceInfo> current = {Pad(10), Synthetic(100), Synthetic(101)};
    current[0].ordinal = 0;
    current[1].ordinal = kSyntheticOrdinal;
    current[2].ordinal = kSyntheticOrdinal;
    RefreshResult result;
    std::vector<uint8_t> fresh;
    std::vector<size_t> order;
    const auto devices = Refresh(current, {Synthetic(101), Pad(10), Synthetic(100)}, &result,
                                 &fresh, &order);
    CHECK_FALSE(result.membership_changed);
    CHECK_FALSE(result.removed);
    CHECK(result.needs_rebuild);
    REQUIRE(devices.size() == 3);
    CHECK(devices[0].id == static_cast<rex::input::DeviceId>(10));
    CHECK(devices[1].id == static_cast<rex::input::DeviceId>(101));
    CHECK(devices[2].id == static_cast<rex::input::DeviceId>(100));
  }

  SECTION("an empty device set stays empty and unchanged") {
    RefreshResult result;
    const auto devices = Refresh({}, {}, &result);
    CHECK_FALSE(result.membership_changed);
    CHECK_FALSE(result.removed);
    CHECK_FALSE(result.needs_rebuild);
    CHECK(devices.empty());
  }

  SECTION("scratch buffers are reused when the set does not change") {
    std::vector<DeviceInfo> current = {Pad(10), Synthetic(100)};
    current[0].ordinal = 0;
    current[1].ordinal = kSyntheticOrdinal;
    std::vector<uint8_t> fresh;
    std::vector<size_t> order;
    RefreshResult first;
    Refresh(current, {Pad(10), Synthetic(100)}, &first, &fresh, &order);
    CHECK_FALSE(first.needs_rebuild);
    CHECK(fresh.empty());
    CHECK(order.empty());

    // A real membership change needs both scratch buffers. Subsequent
    // stable refreshes must preserve their contents and storage.
    RefreshResult added;
    current = Refresh(current, {Pad(10), Pad(11), Synthetic(100)}, &added, &fresh, &order);
    REQUIRE(added.needs_rebuild);
    REQUIRE(fresh.size() == 3);
    REQUIRE(order.size() == 3);
    const auto* old_fresh = fresh.data();
    const auto* old_order = order.data();
    auto expected_fresh = fresh;
    auto expected_order = order;
    RefreshResult second;
    const auto devices = Refresh(current, {Pad(10, "new name"), Pad(11), Synthetic(100)},
                                 &second, &fresh, &order);
    CHECK_FALSE(second.needs_rebuild);
    CHECK(devices[0].name == "new name");
    CHECK(fresh.data() == old_fresh);
    CHECK(order.data() == old_order);
    CHECK(fresh == expected_fresh);
    CHECK(order == expected_order);
  }
}
