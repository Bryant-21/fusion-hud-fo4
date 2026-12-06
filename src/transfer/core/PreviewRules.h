#pragma once
#include <chrono>

namespace fusionhud::transfer::preview {
// The icon renderer's model loads share the IO queue and the frame with the selected item's, which goes first; capped so
// steady scrolling, one load after another, cannot hold the icons back for long.
inline constexpr std::chrono::milliseconds kPreviewFirst{750};
constexpr std::chrono::steady_clock::time_point IconsWaitUntil(bool previewLoading, std::chrono::steady_clock::time_point loadingSince)
{
    return previewLoading ? loadingSince + kPreviewFirst : std::chrono::steady_clock::time_point{};
}

// What BSGraphics::CreateTriShapeDataAccess reads of one of a shape's buffers.
struct BufferCopy {
    bool exists{};
    bool cpuData{};
    bool invalidCpuData{};
};

// CreateTriShapeDataAccess always reads the index buffer, and takes the CPU copies when the index buffer has a valid one;
// it then hands back the vertex copy even when there is none. A particle emitter shape (EmitGeo_*, its positions in
// BSPositionData) has triangles and no vertex data, so Inventory3DManager's bound pass read its vertices through null.
constexpr bool BoundPassReadsNull(BufferCopy vertices, BufferCopy indices)
{
    if (!indices.exists) return true;
    const bool cpuCopies = indices.cpuData && !indices.invalidCpuData && !(vertices.exists && vertices.invalidCpuData);
    return cpuCopies && !(vertices.exists && vertices.cpuData);
}
}
