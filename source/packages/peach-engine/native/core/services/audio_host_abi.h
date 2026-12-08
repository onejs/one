#pragma once
namespace peach::services {
inline constexpr unsigned audioReplyBytes = 4096;
inline constexpr unsigned audioHeaderBytes = 32;
inline constexpr unsigned audioQuantum = 128;
inline constexpr unsigned audioInputCapacity = 8192;
inline constexpr unsigned audioOutputCapacity = 2048;
inline constexpr unsigned audioOutputTarget = 512;
inline constexpr unsigned audioMaxChannels = 32;
}
