#include "graphics/gx_commands.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <stdexcept>
#include <string>

#include "core/hash_bytes.h"
#include "formats/endian.h"

namespace purple {
namespace {

inline std::uint32_t bits(std::uint32_t value, unsigned at, unsigned count) {
    return value >> at & ((1u << count) - 1);
}

inline std::uint16_t load_be16(const std::uint8_t* b) {
    return static_cast<std::uint16_t>(b[0] << 8 | b[1]);
}
inline std::uint16_t load_be16(std::span<const std::uint8_t> b, std::size_t at) {
    return load_be16(b.subspan(at, 2).data());
}
inline std::uint32_t load_be32(const std::uint8_t* b) {
    return std::uint32_t{load_be16(b)} << 16 | load_be16(b + 2);
}

// How an attribute arrives: not at all, in the stream itself, or as a position in an array.
enum Source : unsigned { None = 0, Direct = 1, Index8 = 2, Index16 = 3 };

// Numbers: 0 u8, 1 s8, 2 u16, 3 s16, 4 float.
constexpr std::array<std::size_t, 8> kNumberSize{1, 1, 2, 2, 4, 4, 4, 4};
// Colours: 565, 888, 888x, 4444, 6666, 8888.
constexpr std::array<std::size_t, 8> kColourSize{2, 3, 4, 2, 3, 4, 4, 4};

std::array<std::uint8_t, 4> read_colour(const std::uint8_t* in, unsigned type) {
    const auto wide = [](unsigned v, unsigned size) {
        return static_cast<std::uint8_t>(v << (8 - size) | v >> (2 * size - 8));
    };
    switch (type) {
    case 0: {
        const unsigned c = load_be16(in);
        return {wide(c >> 11, 5), wide(c >> 5 & 63, 6), wide(c & 31, 5), 255};
    }
    case 1:
    case 2: return {in[0], in[1], in[2], 255};
    case 3: {
        const unsigned c = load_be16(in);
        return {wide(c >> 12, 4), wide(c >> 8 & 15, 4), wide(c >> 4 & 15, 4), wide(c & 15, 4)};
    }
    case 4: {
        const unsigned c = unsigned{in[0]} << 16 | unsigned{in[1]} << 8 | in[2];
        return {wide(c >> 18, 6), wide(c >> 12 & 63, 6), wide(c >> 6 & 63, 6), wide(c & 63, 6)};
    }
    default: return {in[0], in[1], in[2], in[3]};
    }
}

std::size_t source_size(unsigned source, std::size_t direct) {
    return source == Direct ? direct : source == Index8 ? 1 : source == Index16 ? 2 : 0;
}

// Normals that come with two more directions may have a position in the array for each.
std::size_t normal_indices(const GxLayout& l) {
    return l.normal >= Index8 && l.normal_count == 9 && l.normal_index3 ? 3 : 1;
}

GxLayout read_layout(const GxState& state, unsigned format) {
    const std::uint32_t low = state.cp[0x50], high = state.cp[0x60];
    const std::uint32_t a = state.cp[0x70 + format], b = state.cp[0x80 + format];
    const std::uint32_t c = state.cp[0x90 + format];
    GxLayout l;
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

    l.size = static_cast<std::size_t>(std::popcount(l.matrices));
    l.size += source_size(l.position, l.position_count * kNumberSize[l.position_type]);
    l.size += source_size(l.normal, l.normal_count * kNumberSize[l.normal_type]) * normal_indices(l);
    for (unsigned i = 0; i < 2; ++i) l.size += source_size(l.colour[i], kColourSize[l.colour_type[i]]);
    for (unsigned i = 0; i < 8; ++i) l.size += source_size(l.uv[i], l.uv_count[i] * kNumberSize[l.uv_type[i]]);
    l.wide = std::ranges::any_of(l.uv + 1, l.uv + 8, [](unsigned source) { return source != None; });
    l.ready = true;
    return l;
}

// One attribute of all the vertices of a shape. In the stream it is always at the same distance.
struct Column {
    unsigned source;
    std::size_t size;           // bytes of the attribute itself
    const std::uint8_t* first;  // in the stream: the attribute, or its position in the array
    std::size_t step;           // from a vertex to the next
    std::span<const std::uint8_t> array;
    std::size_t array_step;
};

// Where a column goes: a part of each vertex.
struct Place {
    std::byte* first;
    std::size_t step;
};

// Calls each(place, bytes) for all vertices. What is outside memory reads as zeros.
template <typename T, typename Each>
void read_column(const Column& column, Place place, std::size_t count, const Each& each) {
    static constexpr std::array<std::uint8_t, 64> kNoData{};
    const std::uint8_t* const array = column.array.data();
    const std::size_t end = column.array.size();
    const auto from_array = [&](std::size_t index) {
        const std::size_t at = index * column.array_step;
        return at + column.size <= end ? array + at : kNoData.data();
    };
    const auto all = [&](const auto& find) {
        const std::uint8_t* in = column.first;
        std::byte* out = place.first;
        for (std::size_t i = 0; i < count; ++i, in += column.step, out += place.step) {
            each(reinterpret_cast<T*>(out), find(in));
        }
    };
    if (column.source == Direct) all([](const std::uint8_t* in) { return in; });
    else if (column.source == Index8) all([&](const std::uint8_t* in) { return from_array(*in); });
    else all([&](const std::uint8_t* in) { return from_array(load_be16(in)); });
}

// The same for `size` numbers of one type.
template <unsigned Size>
void read_numbers(const Column& column, Place place, std::size_t count, unsigned type, unsigned shift) {
    const float scale = 1.0f / static_cast<float>(1u << shift);
    const auto read = [&](std::size_t bytes, const auto& number) {
        read_column<float>(column, place, count, [&](float* to, const std::uint8_t* in) {
            for (unsigned i = 0; i < Size; ++i) to[i] = number(in + i * bytes);
        });
    };
    switch (type) {
    case 0: return read(1, [&](const std::uint8_t* in) { return static_cast<float>(*in) * scale; });
    case 1:
        return read(1, [&](const std::uint8_t* in) {
            return static_cast<float>(static_cast<std::int8_t>(*in)) * scale;
        });
    case 2: return read(2, [&](const std::uint8_t* in) { return static_cast<float>(load_be16(in)) * scale; });
    case 3:
        return read(2, [&](const std::uint8_t* in) {
            return static_cast<float>(static_cast<std::int16_t>(load_be16(in))) * scale;
        });
    default:
        return read(4, [](const std::uint8_t* in) { return std::bit_cast<float>(load_be32(in)); });
    }
}

bool are_lines(std::uint8_t command) { return (command & 0x78) == 0x28 || (command & 0x78) == 0x30; }

// Writes how to join vertices, at most three numbers for each. Returns the end of what it wrote.
std::uint32_t* join(std::uint8_t command, std::uint32_t first, std::uint32_t n, std::uint32_t* next) {
    const auto triangle = [&](std::uint32_t a, std::uint32_t b, std::uint32_t c) {
        next[0] = first + a;
        next[1] = first + b;
        next[2] = first + c;
        next += 3;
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
        for (std::uint32_t i = 1; i < n; i += (command & 0x78) == 0x28 ? 2 : 1) {
            *next++ = first + i - 1;
            *next++ = first + i;
        }
        break;
    default:  // points, which the game does not use for anything we know of
        break;
    }
    return next;
}

// When there are more vertices than this in the graphics card, about 80 MB, it starts again.
constexpr std::size_t kMostKept = 1'500'000;

}  // namespace

GxCommands::GxCommands(Memory memory, GxListener& listener)
    : memory_(std::move(memory)), listener_(listener) {
    state_.bp[0xFE] = 0xFFFFFF;  // commands change every bit unless told otherwise
}

void GxCommands::read(std::span<const std::uint8_t> stream) {
    if (!incomplete_.empty()) {
        incomplete_.insert(incomplete_.end(), stream.begin(), stream.end());
        stream = incomplete_;
    }
    const auto rest = stream.subspan(run(stream));
    incomplete_ = std::vector(rest.begin(), rest.end());
}

std::size_t GxCommands::run(std::span<const std::uint8_t> list) {
    std::size_t done = 0;
    while (done < list.size()) {
        const std::size_t used = step(list.subspan(done));
        if (used == 0) break;
        done += used;
    }
    return done;
}

std::size_t GxCommands::step(std::span<const std::uint8_t> in) {
    const auto complete = [&](std::size_t size) { return in.size() >= size; };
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
        const std::uint32_t address = load_be32(in, 1);
        const auto from = memory_(address);
        const auto list = from.first(std::min<std::size_t>(load_be32(in, 5), from.size()));
        if (!draw_kept(address, list) && run(list) != list.size()) {
            throw std::runtime_error("a list of drawing commands is cut short");
        }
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
        const GxLayout& vertex = layout(command & 7);
        const std::size_t size = 3 + count * vertex.size;
        if (!complete(size)) return 0;
        if (count > 0) draw_shape(vertex, command, in.subspan(3, size - 3), static_cast<std::uint32_t>(count));
        return size;
    }
    throw std::runtime_error("unknown drawing command " + std::to_string(command));
}

void GxCommands::set_xf(std::size_t at, std::uint32_t value) {
    if (state_.xf[at] == value) return;
    state_.xf[at] = value;
    if (at < 0x400) {
        ++state_.matrices_version;
    } else if (at < 0x500) {
        ++state_.normals_version;
    } else {
        if (at < 0x600) ++state_.finals_version;
        ++state_.transform_version;
    }
}

void GxCommands::set_cp(std::uint8_t reg, std::uint32_t value) {
    // Only the high part of these numbers matters: 0x50 to 0x57 are the same register.
    if ((reg & 0xF0) == 0x50 || (reg & 0xF0) == 0x60) reg &= 0xF0;
    if (state_.cp[reg] == value) return;
    state_.cp[reg] = value;
    if (reg >= 0x50 && reg < 0xA0) {
        for (GxLayout& layout : layouts_) layout.ready = false;
    }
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
        if ((value & 0x4000) && listener_.shapes.kept_before > kMostKept) {  // the picture is finished
            kept_lists_.clear();
            listener_.shapes.kept_before = listener_.shapes.kept_indices_before = 0;
        }
    }
}

const GxLayout& GxCommands::layout(unsigned format) {
    if (!layouts_[format].ready) layouts_[format] = read_layout(state_, format);
    return layouts_[format];
}

template <typename Vertex>
GxCommands::About GxCommands::read_vertices(const GxLayout& l, std::span<const std::uint8_t> in,
                                            std::size_t count, Vertex* to) {
    Vertex usual;
    usual.matrices[0] = static_cast<std::uint8_t>(bits(state_.cp[0x30], 0, 6));
    for (unsigned i = 0; i < 4; ++i) {
        usual.matrices[1 + i] = static_cast<std::uint8_t>(bits(state_.cp[0x30], 6 + 6 * i, 6));
        usual.matrices[5 + i] = static_cast<std::uint8_t>(bits(state_.cp[0x40], 6 * i, 6));
    }
    std::uninitialized_fill_n(to, count, usual);
    About about;
    const auto place = [&](std::size_t offset) {
        return Place{reinterpret_cast<std::byte*>(to) + offset, sizeof(Vertex)};
    };

    std::size_t at = 0;
    // The next attribute, which may be in one of the twelve arrays.
    const auto next = [&](unsigned source, std::size_t array, std::size_t size) {
        Column column{source, size, in.data() + at, l.size, {}, 0};
        if (source >= Index8) {
            column.array = memory_(state_.cp[0xA0 + array]);
            column.array_step = state_.cp[0xB0 + array];
            if (used_) {
                Used& used = (*used_)[array];
                used.size = std::max(used.size, size);
                for (std::size_t i = 0; i < count; ++i) {
                    const std::uint8_t* const at_vertex = column.first + i * column.step;
                    const std::uint32_t index = source == Index8 ? *at_vertex : load_be16(at_vertex);
                    used.first = std::min(used.first, index);
                    used.last = std::max(used.last, index);
                }
            }
        }
        at += source_size(source, size);
        return column;
    };
    for (unsigned i = 0; i < 9; ++i) {
        if (!(l.matrices >> i & 1)) continue;
        read_column<std::uint8_t>(
            next(Direct, 0, 1), place(offsetof(GxVertex, matrices) + i), count,
            [&](std::uint8_t* to, const std::uint8_t* from) {
                *to = static_cast<std::uint8_t>(*from & 63);
                i == 0 ? about.rows.add_position(*to) : about.rows.add_texture(*to);
            });
    }
    if (l.position) {
        const auto read = l.position_count == 2 ? read_numbers<2> : read_numbers<3>;
        read(next(l.position, 0, l.position_count * kNumberSize[l.position_type]),
             place(offsetof(GxVertex, position)), count, l.position_type, l.position_shift);
    }
    if (l.normal) {
        // Normals have a fixed scale: 1.0 is 64 in a byte and 16384 in a half.
        const unsigned shift = l.normal_type == 1 ? 6 : l.normal_type == 3 ? 14 : 0;
        read_numbers<3>(next(l.normal, 1, l.normal_count * kNumberSize[l.normal_type]),
                        place(offsetof(GxVertex, normal)), count, l.normal_type, shift);
        at += source_size(l.normal, 0) * (normal_indices(l) - 1);
    }
    for (unsigned i = 0; i < 2; ++i) {
        if (!l.colour[i]) continue;
        const unsigned type = l.colour_type[i];
        std::uint8_t alphas = 255;
        using Colour = std::array<std::uint8_t, 4>;
        read_column<Colour>(next(l.colour[i], 2 + i, kColourSize[type]),
                            place(offsetof(GxVertex, colour) + i * sizeof(Colour)), count,
                            [&](Colour* to, const std::uint8_t* from) {
                                *to = read_colour(from, type);
                                alphas &= (*to)[3];
                            });
        about.opaque_colours &= alphas == 255;
    }
    for (unsigned i = 0; i < 8; ++i) {
        if (!l.uv[i]) continue;
        const auto read = l.uv_count[i] == 1 ? read_numbers<1> : read_numbers<2>;
        const std::size_t offset = i == 0 ? offsetof(GxVertex, uv) : sizeof(GxVertex) + (i - 1) * 8;
        read(next(l.uv[i], 4 + i, l.uv_count[i] * kNumberSize[l.uv_type[i]]), place(offset), count,
             l.uv_type[i], l.uv_shift[i]);
    }
    return about;
}

void GxCommands::draw(const About& vertices) {
    if (draw_.index_count == 0) return;
    draw_.opaque_colours = vertices.opaque_colours;
    draw_.rows = vertices.rows;
    draw_.rows.add_position(bits(state_.cp[0x30], 0, 6));
    const std::uint32_t textures = std::min(state_.xf[0x103F] & 15, 8u);
    for (std::uint32_t i = 0; i < textures; ++i) {
        draw_.rows.add_texture(i < 4 ? bits(state_.cp[0x30], 6 + 6 * i, 6) : bits(state_.cp[0x40], 6 * (i - 4), 6));
    }
    listener_.draw(state_, draw_);
}

void GxCommands::draw_shape(const GxLayout& layout, std::uint8_t command, std::span<const std::uint8_t> in,
                            std::uint32_t count) {
    GxShapes& shapes = listener_.shapes;
    About about;
    if (layout.wide) {
        draw_.vertices = GxVertices::Wide;
        draw_.first_vertex = shapes.wide_vertices.size();
        about = read_vertices(layout, in, count, shapes.wide_vertices.add(count));
    } else {
        draw_.vertices = GxVertices::Plain;
        draw_.first_vertex = shapes.vertices.size();
        about = read_vertices(layout, in, count, shapes.vertices.add(count));
    }
    draw_.shape = are_lines(command) ? GxShape::Lines : GxShape::Triangles;
    draw_.first_index = shapes.indices.size();
    std::uint32_t* const start = shapes.indices.add(std::size_t{count} * 3);
    std::uint32_t* const end = join(command, static_cast<std::uint32_t>(draw_.first_vertex), count, start);
    draw_.index_count = static_cast<std::size_t>(end - start);
    shapes.indices.shorten(draw_.first_index + draw_.index_count);
    draw(about);
}

std::size_t GxCommands::ListHash::operator()(const ListKey& key) const {
    static_assert(std::has_unique_object_representations_v<ListKey>);
    return hash_bytes({reinterpret_cast<const std::uint8_t*>(&key), sizeof key});
}

GxCommands::ListKey GxCommands::key_of(std::uint32_t address, std::uint32_t size, const GxLayout& l,
                                       unsigned format) const {
    ListKey key{address, size};
    key.settings = {state_.cp[0x30], state_.cp[0x40], state_.cp[0x50], state_.cp[0x60],
                    state_.cp[0x70 + format], state_.cp[0x80 + format], state_.cp[0x90 + format]};
    const auto add = [&](unsigned source, std::size_t array) {
        if (source < Index8) return;
        key.arrays[array] = state_.cp[0xA0 + array];
        key.steps[array] = state_.cp[0xB0 + array];
    };
    add(l.position, 0);
    add(l.normal, 1);
    for (unsigned i = 0; i < 2; ++i) add(l.colour[i], 2 + i);
    for (unsigned i = 0; i < 8; ++i) add(l.uv[i], 4 + i);
    return key;
}

std::uint64_t GxCommands::hash_of(std::span<const std::uint8_t> list, const KeptList& kept) const {
    std::uint64_t hash = hash_bytes(list);
    for (const KeptList::Part& part : kept.parts) {
        const auto from = memory_(part.address);
        hash = std::rotl(hash, 7) * 3 + hash_bytes(from.first(std::min<std::size_t>(part.size, from.size())));
    }
    return hash;
}

bool GxCommands::draw_kept(std::uint32_t address, std::span<const std::uint8_t> list) {
    if (list.empty() || list[0] < 0x80) return false;
    const unsigned format = list[0] & 7;
    const GxLayout& l = layout(format);
    if (l.wide || normal_indices(l) != 1) return false;
    KeptList& kept = kept_lists_[key_of(address, static_cast<std::uint32_t>(list.size()), l, format)];
    if (kept.state == KeptList::Useless) return false;
    const std::uint64_t hash = hash_of(list, kept);
    if (kept.state != KeptList::Ready || hash != kept.hash) {
        // One that is only used once, or that changes all the time, is not worth it.
        if (kept.state == KeptList::New || (kept.state == KeptList::Seen && hash != kept.hash)) {
            kept.state = KeptList::Seen;
            kept.hash = hash;
            return false;
        }
        if ((kept.state == KeptList::Ready && ++kept.changes > 3) || !keep(list, l, kept)) {
            kept = {KeptList::Useless};
            return false;
        }
    }
    if (kept.index_count == 0) return true;
    draw_.shape = GxShape::Triangles;
    draw_.vertices = GxVertices::Kept;
    draw_.first_vertex = 0;
    draw_.first_index = kept.first_index;
    draw_.index_count = kept.index_count;
    draw_.reach = kept.reach;
    draw_.lowest = kept.lowest;
    draw_.highest = kept.highest;
    draw(kept.about);
    return true;
}

bool GxCommands::keep(std::span<const std::uint8_t> list, const GxLayout& l, KeptList& kept) {
    GxShapes& shapes = listener_.shapes;
    const std::size_t before = shapes.kept.size(), indices_before = shapes.kept_indices.size();
    std::array<Used, 12> used;
    kept.about = {};
    for (std::size_t at = 0; at < list.size();) {
        const std::uint8_t command = list[at];
        if (command == 0) {
            ++at;
            continue;
        }
        const std::size_t count = at + 3 <= list.size() ? load_be16(list, at + 1) : 0;
        const std::size_t size = 3 + count * l.size;
        if (command < 0x80 || (command & 7) != (list[0] & 7) || are_lines(command) || at + size > list.size() ||
            at + 3 > list.size()) {
            shapes.kept.shorten(before);
            shapes.kept_indices.shorten(indices_before);
            return false;
        }
        const auto first = static_cast<std::uint32_t>(shapes.kept_before + shapes.kept.size());
        used_ = &used;
        const About about = read_vertices(l, list.subspan(at + 3, size - 3), count, shapes.kept.add(count));
        kept.about.opaque_colours &= about.opaque_colours;
        kept.about.rows.positions = std::max(kept.about.rows.positions, about.rows.positions);
        kept.about.rows.normals = std::max(kept.about.rows.normals, about.rows.normals);
        used_ = nullptr;
        const std::size_t joined = shapes.kept_indices.size();
        std::uint32_t* const start = shapes.kept_indices.add(count * 3);
        const auto* const end = join(command, first, static_cast<std::uint32_t>(count), start);
        shapes.kept_indices.shorten(joined + static_cast<std::size_t>(end - start));
        at += size;
    }
    kept.reach = 0;
    kept.lowest.fill(1e9f);
    kept.highest.fill(-1e9f);
    for (std::size_t i = before; i < shapes.kept.size(); ++i) {
        const std::array<float, 3>& place = shapes.kept.data()[i].position;
        kept.reach = std::max(kept.reach, std::hypot(place[0], place[1], place[2]));
        for (std::size_t n = 0; n < 3; ++n) {
            kept.lowest[n] = std::min(kept.lowest[n], place[n]);
            kept.highest[n] = std::max(kept.highest[n], place[n]);
        }
    }
    kept.first_index = shapes.kept_indices_before + indices_before;
    kept.index_count = shapes.kept_indices.size() - indices_before;
    kept.parts.clear();
    for (std::size_t i = 0; i < used.size(); ++i) {
        if (used[i].size == 0) continue;
        const std::uint32_t array = state_.cp[0xA0 + i], step = state_.cp[0xB0 + i];
        kept.parts.push_back({array + used[i].first * step, (used[i].last - used[i].first) * step +
                                                                static_cast<std::uint32_t>(used[i].size)});
    }
    kept.hash = hash_of(list, kept);
    kept.state = KeptList::Ready;
    return true;
}

}  // namespace purple
