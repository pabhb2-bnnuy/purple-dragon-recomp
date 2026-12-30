#include "graphics/gx_commands.h"

#include <algorithm>
#include <bit>
#include <stdexcept>
#include <string>

#include "formats/endian.h"

namespace ember {
namespace {

inline std::uint32_t bits(std::uint32_t value, unsigned at, unsigned count) {
    return value >> at & ((1u << count) - 1);
}

inline std::uint16_t load_be16(std::span<const std::uint8_t> b, std::size_t at) {
    return static_cast<std::uint16_t>(b[at] << 8 | b[at + 1]);
}

// How an attribute arrives: not at all, in the stream itself, or as a position in an array.
enum Source : unsigned { None = 0, Direct = 1, Index8 = 2, Index16 = 3 };

// Numbers: 0 u8, 1 s8, 2 u16, 3 s16, 4 float.
constexpr std::array<std::size_t, 8> kNumberSize{1, 1, 2, 2, 4, 4, 4, 4};
// Colours: 565, 888, 888x, 4444, 6666, 8888.
constexpr std::array<std::size_t, 8> kColourSize{2, 3, 4, 2, 3, 4, 4, 4};

float read_number(std::span<const std::uint8_t> in, std::size_t index, unsigned type, unsigned shift) {
    const std::size_t at = index * kNumberSize[type];
    const float scale = 1.0f / static_cast<float>(1u << shift);
    switch (type) {
    case 0: return static_cast<float>(in[at]) * scale;
    case 1: return static_cast<float>(static_cast<std::int8_t>(in[at])) * scale;
    case 2: return static_cast<float>(load_be16(in, at)) * scale;
    case 3: return static_cast<float>(static_cast<std::int16_t>(load_be16(in, at))) * scale;
    default: return std::bit_cast<float>(load_be32(in, at));
    }
}

std::array<std::uint8_t, 4> read_colour(std::span<const std::uint8_t> in, unsigned type) {
    const auto wide = [](unsigned v, unsigned size) {
        return static_cast<std::uint8_t>(v << (8 - size) | v >> (2 * size - 8));
    };
    switch (type) {
    case 0: {
        const unsigned c = load_be16(in, 0);
        return {wide(c >> 11, 5), wide(c >> 5 & 63, 6), wide(c & 31, 5), 255};
    }
    case 1:
    case 2: return {in[0], in[1], in[2], 255};
    case 3: {
        const unsigned c = load_be16(in, 0);
        return {wide(c >> 12, 4), wide(c >> 8 & 15, 4), wide(c >> 4 & 15, 4), wide(c & 15, 4)};
    }
    case 4: {
        const unsigned c = unsigned{in[0]} << 16 | unsigned{in[1]} << 8 | in[2];
        return {wide(c >> 18, 6), wide(c >> 12 & 63, 6), wide(c >> 6 & 63, 6), wide(c & 63, 6)};
    }
    default: return {in[0], in[1], in[2], in[3]};
    }
}

// How the chip is told to read one vertex: vertex descriptor and format, unpacked.
struct Layout {
    unsigned matrices;  // one bit each: position, then the eight texture coordinates
    unsigned position, normal, colour[2], uv[8];
    unsigned position_count, position_type, position_shift;
    unsigned normal_count, normal_type;
    bool normal_index3;
    unsigned colour_type[2];
    unsigned uv_count[8], uv_type[8], uv_shift[8];
};

Layout read_layout(const GxState& state, unsigned format) {
    const std::uint32_t low = state.cp[0x50], high = state.cp[0x60];
    const std::uint32_t a = state.cp[0x70 + format], b = state.cp[0x80 + format];
    const std::uint32_t c = state.cp[0x90 + format];
    Layout l{};
    l.matrices = bits(low, 0, 9);
    l.position = bits(low, 9, 2);
    l.normal = bits(low, 11, 2);
    l.colour[0] = bits(low, 13, 2);
    l.colour[1] = bits(low, 15, 2);
    for (unsigned i = 0; i < 8; ++i) l.uv[i] = bits(high, i * 2, 2);
    l.position_count = 2 + bits(a, 0, 1);
    l.position_type = bits(a, 1, 3);
    l.position_shift = l.position_type == 4 ? 0 : bits(a, 4, 5);
    l.normal_count = bits(a, 9, 1) ? 9 : 3;
    l.normal_type = bits(a, 10, 3);
    l.normal_index3 = bits(a, 31, 1) != 0;
    l.colour_type[0] = bits(a, 14, 3);
    l.colour_type[1] = bits(a, 18, 3);
    const auto uv = [&](unsigned i, unsigned count, unsigned type, unsigned shift) {
        l.uv_count[i] = 1 + count;
        l.uv_type[i] = type;
        l.uv_shift[i] = type == 4 ? 0 : shift;
    };
    uv(0, bits(a, 21, 1), bits(a, 22, 3), bits(a, 25, 5));
    uv(1, bits(b, 0, 1), bits(b, 1, 3), bits(b, 4, 5));
    uv(2, bits(b, 9, 1), bits(b, 10, 3), bits(b, 13, 5));
    uv(3, bits(b, 18, 1), bits(b, 19, 3), bits(b, 22, 5));
    uv(4, bits(b, 27, 1), bits(b, 28, 3), bits(c, 0, 5));
    uv(5, bits(c, 5, 1), bits(c, 6, 3), bits(c, 9, 5));
    uv(6, bits(c, 14, 1), bits(c, 15, 3), bits(c, 18, 5));
    uv(7, bits(c, 23, 1), bits(c, 24, 3), bits(c, 27, 5));
    return l;
}

std::size_t source_size(unsigned source, std::size_t direct) {
    return source == Direct ? direct : source == Index8 ? 1 : source == Index16 ? 2 : 0;
}

}  // namespace

float GxState::xf_float(std::size_t at) const { return std::bit_cast<float>(xf[at]); }

GxCommands::GxCommands(Memory memory, GxListener& listener)
    : memory_(std::move(memory)), listener_(listener) {
    state_.bp[0xFE] = 0xFFFFFF;  // commands change every bit unless told otherwise
}

void GxCommands::write(std::uint32_t size, std::uint32_t value) {
    for (std::uint32_t i = 0; i < size; ++i) {
        waiting_.push_back(static_cast<std::uint8_t>(value >> 8 * (size - 1 - i)));
    }
    while (waiting_.size() >= needed_) {
        const std::size_t used = step(waiting_);
        if (used == 0) return;
        waiting_.erase(waiting_.begin(), waiting_.begin() + static_cast<std::ptrdiff_t>(used));
        needed_ = 1;
    }
}

void GxCommands::run(std::span<const std::uint8_t> list) {
    while (!list.empty()) {
        const std::size_t used = step(list);
        if (used == 0) throw std::runtime_error("a list of drawing commands is cut short");
        list = list.subspan(used);
    }
    needed_ = 1;
}

std::size_t GxCommands::step(std::span<const std::uint8_t> in) {
    const auto complete = [&](std::size_t size) {
        needed_ = size;
        return in.size() >= size;
    };
    const std::uint8_t command = in[0];
    if (command == 0x00 || command == 0x48) return 1;  // nothing; forget cached vertices
    if (command == 0x08) {
        if (!complete(6)) return 0;
        set_cp(in[1], load_be32(in, 2));
        return 6;
    }
    if (command == 0x10) {
        if (!complete(5)) return 0;
        const std::size_t count = load_be16(in, 1) + 1u, address = load_be16(in, 3);
        if (!complete(5 + count * 4)) return 0;
        for (std::size_t i = 0; i < count && address + i < state_.xf.size(); ++i) {
            set_xf(address + i, load_be32(in, 5 + i * 4));
        }
        return 5 + count * 4;
    }
    if ((command & 0xE7) == 0x20) {  // matrices and lights taken from an array
        if (!complete(5)) return 0;
        const std::size_t array = 12 + bits(command, 3, 2);
        const std::uint32_t what = load_be16(in, 3);
        const std::size_t count = bits(what, 12, 4) + 1, address = bits(what, 0, 12);
        const auto from =
            memory_(state_.cp[0xA0 + array] + load_be16(in, 1) * state_.cp[0xB0 + array]);
        for (std::size_t i = 0; i < count && from.size() >= i * 4 + 4; ++i) {
            set_xf(address + i, load_be32(from, i * 4));
        }
        return 5;
    }
    if (command == 0x40) {
        if (!complete(9)) return 0;
        const auto list = memory_(load_be32(in, 1));
        const std::size_t size = std::min<std::size_t>(load_be32(in, 5), list.size());
        run(list.first(size));
        return 9;
    }
    if (command == 0x61) {
        if (!complete(5)) return 0;
        set_bp(load_be32(in, 1));
        return 5;
    }
    if (command >= 0x80) {
        if (!complete(3)) return 0;
        const std::size_t count = load_be16(in, 1);
        const std::size_t size = 3 + count * vertex_size(command & 7);
        if (!complete(size)) return 0;
        if (count > 0) read_vertices(command, in.subspan(3, size - 3), count);
        return size;
    }
    throw std::runtime_error("unknown drawing command " + std::to_string(command));
}

void GxCommands::set_xf(std::size_t at, std::uint32_t value) {
    if (state_.xf[at] == value) return;
    state_.xf[at] = value;
    ++(at < 0x600 ? state_.matrices_version : state_.transform_version);
}

void GxCommands::set_cp(std::uint8_t reg, std::uint32_t value) {
    // Only the high part of these numbers matters: 0x50 to 0x57 are the same register.
    if ((reg & 0xF0) == 0x50 || (reg & 0xF0) == 0x60) reg &= 0xF0;
    state_.cp[reg] = value;
}

void GxCommands::set_bp(std::uint32_t value) {
    const std::uint32_t reg = value >> 24;
    // Register 0xFE says which bits the next command changes.
    const std::uint32_t mask = state_.bp[0xFE];
    if (reg != 0xFE) {
        value = (state_.bp[reg] & ~mask) | (value & mask);
        state_.bp[0xFE] = 0xFFFFFF;
    }
    value &= 0xFFFFFF;
    if (state_.bp[reg] != value || (reg >= 0xE0 && reg < 0xE8)) ++state_.pixels_version;
    state_.bp[reg] = value;
    if (reg >= 0xE0 && reg < 0xE8) {
        const auto wide = [&](unsigned at) {  // 11 bits, with sign
            return static_cast<std::int32_t>(value << (21 - at)) >> 21;
        };
        auto& colour = (value & 0x800000 ? state_.tev_constant : state_.tev_colour)[(reg - 0xE0) / 2];
        if (reg % 2 == 0) {
            colour[0] = wide(0);
            colour[3] = wide(12);
        } else {
            colour[2] = wide(0);
            colour[1] = wide(12);
        }
    } else if (reg == 0x52) {
        listener_.copy(state_);
    }
}

std::size_t GxCommands::vertex_size(unsigned format) const {
    const Layout l = read_layout(state_, format);
    std::size_t size = static_cast<std::size_t>(std::popcount(l.matrices));
    size += source_size(l.position, l.position_count * kNumberSize[l.position_type]);
    size += source_size(l.normal, l.normal_count * kNumberSize[l.normal_type]) *
            (l.normal >= Index8 && l.normal_count == 9 && l.normal_index3 ? 3 : 1);
    for (unsigned i = 0; i < 2; ++i) size += source_size(l.colour[i], kColourSize[l.colour_type[i]]);
    for (unsigned i = 0; i < 8; ++i) {
        size += source_size(l.uv[i], l.uv_count[i] * kNumberSize[l.uv_type[i]]);
    }
    return size;
}

void GxCommands::read_vertices(std::uint8_t command, std::span<const std::uint8_t> in,
                               std::size_t count) {
    const Layout l = read_layout(state_, command & 7);
    static constexpr std::array<std::uint8_t, 64> kNoData{};
    std::array<std::span<const std::uint8_t>, 12> arrays;
    const auto find_array = [&](unsigned source, std::size_t i) {
        if (source >= Index8) arrays[i] = memory_(state_.cp[0xA0 + i]);
    };
    find_array(l.position, 0);
    find_array(l.normal, 1);
    for (std::size_t i = 0; i < 2; ++i) find_array(l.colour[i], 2 + i);
    for (std::size_t i = 0; i < 8; ++i) find_array(l.uv[i], 4 + i);

    std::size_t at = 0;
    // The bytes of the next attribute, wherever they are.
    const auto next = [&](unsigned source, std::size_t array, std::size_t size) {
        if (source == Direct) {
            at += size;
            return in.subspan(at - size, size);
        }
        const std::size_t index = source == Index8 ? in[at] : load_be16(in, at);
        at += source == Index8 ? 1 : 2;
        const std::size_t offset = index * state_.cp[0xB0 + array];
        if (offset + size > arrays[array].size()) return std::span(kNoData).first(size);
        return arrays[array].subspan(offset, size);
    };

    GxDraw& draw = draw_;
    draw.shape = GxShape::Triangles;
    draw.vertices.assign(count, {});
    draw.indices.clear();
    draw.opaque_colours = true;
    std::array<std::uint8_t, 9> usual{};
    usual[0] = static_cast<std::uint8_t>(bits(state_.cp[0x30], 0, 6));
    for (unsigned i = 0; i < 4; ++i) {
        usual[1 + i] = static_cast<std::uint8_t>(bits(state_.cp[0x30], 6 + 6 * i, 6));
        usual[5 + i] = static_cast<std::uint8_t>(bits(state_.cp[0x40], 6 * i, 6));
    }
    for (GxVertex& v : draw.vertices) {
        for (unsigned i = 0; i < 9; ++i) {
            v.matrices[i] = l.matrices >> i & 1 ? static_cast<std::uint8_t>(in[at++] & 63) : usual[i];
        }
        if (l.position) {
            const auto from =
                next(l.position, 0, l.position_count * kNumberSize[l.position_type]);
            for (unsigned i = 0; i < l.position_count; ++i) {
                v.position[i] = read_number(from, i, l.position_type, l.position_shift);
            }
        }
        if (l.normal) {
            const auto from = next(l.normal, 1, l.normal_count * kNumberSize[l.normal_type]);
            // Normals have a fixed scale: 1.0 is 64 in a byte and 16384 in a half.
            const unsigned shift = l.normal_type == 1 ? 6 : l.normal_type == 3 ? 14 : 0;
            for (unsigned i = 0; i < 3; ++i) {
                v.normal[i] = read_number(from, i, l.normal_type, shift);
            }
            if (l.normal >= Index8 && l.normal_count == 9 && l.normal_index3) {
                at += l.normal == Index8 ? 2 : 4;
            }
        }
        for (unsigned i = 0; i < 2; ++i) {
            if (l.colour[i]) {
                v.colour[i] = read_colour(next(l.colour[i], 2 + i, kColourSize[l.colour_type[i]]),
                                          l.colour_type[i]);
                draw.opaque_colours &= v.colour[i][3] == 255;
            }
        }
        for (unsigned i = 0; i < 8; ++i) {
            if (!l.uv[i]) continue;
            const auto from = next(l.uv[i], 4 + i, l.uv_count[i] * kNumberSize[l.uv_type[i]]);
            for (unsigned axis = 0; axis < l.uv_count[i]; ++axis) {
                v.uv[i][axis] = read_number(from, axis, l.uv_type[i], l.uv_shift[i]);
            }
        }
    }

    const auto n = static_cast<std::uint32_t>(count);
    const auto triangle = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        draw.indices.insert(draw.indices.end(), {a, b, c});
    };
    switch (command & 0x78) {
    case 0x00:  // squares
    case 0x08:
        for (std::uint32_t i = 0; i + 4 <= n; i += 4) {
            triangle(i, i + 1, i + 2);
            triangle(i, i + 2, i + 3);
        }
        break;
    case 0x10:  // triangles
        for (std::uint32_t i = 0; i + 3 <= n; i += 3) triangle(i, i + 1, i + 2);
        break;
    case 0x18:  // strip
        for (std::uint32_t i = 2; i < n; ++i) triangle(i - 2 + (i & 1), i - 1 - (i & 1), i);
        break;
    case 0x20:  // fan
        for (std::uint32_t i = 2; i < n; ++i) triangle(0, i - 1, i);
        break;
    case 0x28:  // lines
    case 0x30:  // strip of lines
        draw.shape = GxShape::Lines;
        for (std::uint32_t i = 1; i < n; i += (command & 0x78) == 0x28 ? 2 : 1) {
            draw.indices.insert(draw.indices.end(), {i - 1, i});
        }
        break;
    default:  // points, which the game does not use for anything we know of
        break;
    }
    if (!draw.indices.empty()) listener_.draw(state_, draw);
}

}  // namespace ember
