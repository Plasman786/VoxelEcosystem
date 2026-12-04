#include "voxel_application/BlockTextureAtlas.hpp"

#include "voxel_renderer/GL.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <fstream>
#include <iterator>
#include <limits>
#include <map>
#include <stdexcept>
#include <system_error>
#include <string>
#include <variant>
#include <utility>
#include <vector>

namespace voxel_application {
namespace {

class JsonValue {
public:
    using Object = std::map<std::string, JsonValue>;
    using Array = std::vector<JsonValue>;
    using Storage = std::variant<std::nullptr_t, bool, double, std::string, Object, Array>;

    explicit JsonValue(Storage value) : value_(std::move(value)) {}

    const Object& object(const std::string& context) const {
        const auto* value = std::get_if<Object>(&value_);
        if (value == nullptr) throw std::runtime_error(context + " must be a JSON object");
        return *value;
    }

    const Array& array(const std::string& context) const {
        const auto* value = std::get_if<Array>(&value_);
        if (value == nullptr) throw std::runtime_error(context + " must be a JSON array");
        return *value;
    }

    const std::string& string(const std::string& context) const {
        const auto* value = std::get_if<std::string>(&value_);
        if (value == nullptr) throw std::runtime_error(context + " must be a string");
        return *value;
    }

    double number(const std::string& context) const {
        const auto* value = std::get_if<double>(&value_);
        if (value == nullptr || !std::isfinite(*value)) {
            throw std::runtime_error(context + " must be a finite number");
        }
        return *value;
    }

    const JsonValue& at(const std::string& key, const std::string& context) const {
        const auto& values = object(context);
        const auto found = values.find(key);
        if (found == values.end()) throw std::runtime_error(context + " is missing key '" + key + "'");
        return found->second;
    }

    const JsonValue* find(const std::string& key) const {
        const auto* values = std::get_if<Object>(&value_);
        if (values == nullptr) return nullptr;
        const auto found = values->find(key);
        return found == values->end() ? nullptr : &found->second;
    }

private:
    Storage value_;
};

class JsonParser {
public:
    explicit JsonParser(std::string source) : source_(std::move(source)) {}

    JsonValue parse() {
        skipWhitespace();
        JsonValue result = parseValue(0);
        skipWhitespace();
        if (position_ != source_.size()) fail("unexpected characters after JSON value");
        return result;
    }

private:
    [[noreturn]] void fail(const std::string& message) const {
        throw std::runtime_error("JSON parse error at byte " + std::to_string(position_) + ": " + message);
    }

    void skipWhitespace() {
        while (position_ < source_.size()) {
            const char c = source_[position_];
            if (c != ' ' && c != '\t' && c != '\r' && c != '\n') break;
            ++position_;
        }
    }

    bool consume(char expected) {
        skipWhitespace();
        if (position_ >= source_.size() || source_[position_] != expected) return false;
        ++position_;
        return true;
    }

    void expect(char expected) {
        if (!consume(expected)) fail(std::string("expected '") + expected + "'");
    }

    std::string parseString() {
        expect('"');
        std::string result;
        while (position_ < source_.size()) {
            const unsigned char c = static_cast<unsigned char>(source_[position_++]);
            if (c == '"') return result;
            if (c < 0x20U) fail("unescaped control character in string");
            if (c != '\\') {
                result.push_back(static_cast<char>(c));
                continue;
            }
            if (position_ >= source_.size()) fail("unfinished string escape");
            const char escaped = source_[position_++];
            switch (escaped) {
            case '"': result.push_back('"'); break;
            case '\\': result.push_back('\\'); break;
            case '/': result.push_back('/'); break;
            case 'b': result.push_back('\b'); break;
            case 'f': result.push_back('\f'); break;
            case 'n': result.push_back('\n'); break;
            case 'r': result.push_back('\r'); break;
            case 't': result.push_back('\t'); break;
            case 'u': {
                if (source_.size() - position_ < 4U) fail("short Unicode escape");
                unsigned codepoint = 0;
                for (int i = 0; i < 4; ++i) {
                    const char digit = source_[position_++];
                    codepoint <<= 4U;
                    if (digit >= '0' && digit <= '9') codepoint |= static_cast<unsigned>(digit - '0');
                    else if (digit >= 'a' && digit <= 'f') codepoint |= static_cast<unsigned>(digit - 'a' + 10);
                    else if (digit >= 'A' && digit <= 'F') codepoint |= static_cast<unsigned>(digit - 'A' + 10);
                    else fail("invalid Unicode escape");
                }
                if (codepoint <= 0x7fU) result.push_back(static_cast<char>(codepoint));
                else if (codepoint <= 0x7ffU) {
                    result.push_back(static_cast<char>(0xc0U | (codepoint >> 6U)));
                    result.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
                } else {
                    result.push_back(static_cast<char>(0xe0U | (codepoint >> 12U)));
                    result.push_back(static_cast<char>(0x80U | ((codepoint >> 6U) & 0x3fU)));
                    result.push_back(static_cast<char>(0x80U | (codepoint & 0x3fU)));
                }
                break;
            }
            default: fail("unknown string escape");
            }
        }
        fail("unterminated string");
    }

    JsonValue parseNumber() {
        const std::size_t start = position_;
        if (position_ < source_.size() && source_[position_] == '-') ++position_;
        if (position_ >= source_.size()) fail("incomplete number");
        if (source_[position_] == '0') ++position_;
        else {
            if (source_[position_] < '1' || source_[position_] > '9') fail("invalid number");
            while (position_ < source_.size() && source_[position_] >= '0' && source_[position_] <= '9') ++position_;
        }
        if (position_ < source_.size() && source_[position_] == '.') {
            ++position_;
            const std::size_t fractionStart = position_;
            while (position_ < source_.size() && source_[position_] >= '0' && source_[position_] <= '9') ++position_;
            if (fractionStart == position_) fail("fraction requires digits");
        }
        if (position_ < source_.size() && (source_[position_] == 'e' || source_[position_] == 'E')) {
            ++position_;
            if (position_ < source_.size() && (source_[position_] == '+' || source_[position_] == '-')) ++position_;
            const std::size_t exponentStart = position_;
            while (position_ < source_.size() && source_[position_] >= '0' && source_[position_] <= '9') ++position_;
            if (exponentStart == position_) fail("exponent requires digits");
        }
        try {
            return JsonValue(std::stod(source_.substr(start, position_ - start)));
        } catch (const std::exception&) {
            fail("number is outside supported range");
        }
    }

    JsonValue parseObject(unsigned depth) {
        expect('{');
        JsonValue::Object values;
        if (consume('}')) return JsonValue(std::move(values));
        while (true) {
            skipWhitespace();
            if (position_ >= source_.size() || source_[position_] != '"') fail("object key must be a string");
            std::string key = parseString();
            expect(':');
            JsonValue value = parseValue(depth + 1U);
            if (!values.emplace(std::move(key), std::move(value)).second) fail("duplicate object key");
            if (consume('}')) break;
            expect(',');
        }
        return JsonValue(std::move(values));
    }

    JsonValue parseArray(unsigned depth) {
        expect('[');
        JsonValue::Array values;
        if (consume(']')) return JsonValue(std::move(values));
        while (true) {
            values.push_back(parseValue(depth + 1U));
            if (consume(']')) break;
            expect(',');
        }
        return JsonValue(std::move(values));
    }

    JsonValue parseValue(unsigned depth) {
        if (depth > 64U) fail("JSON nesting limit exceeded");
        skipWhitespace();
        if (position_ >= source_.size()) fail("unexpected end of input");
        const char c = source_[position_];
        if (c == '{') return parseObject(depth);
        if (c == '[') return parseArray(depth);
        if (c == '"') return JsonValue(parseString());
        if (c == '-' || (c >= '0' && c <= '9')) return parseNumber();
        const auto consumeLiteral = [this](const char* literal) {
            const std::string token(literal);
            if (source_.compare(position_, token.size(), token) != 0) return false;
            position_ += token.size();
            return true;
        };
        if (consumeLiteral("true")) return JsonValue(true);
        if (consumeLiteral("false")) return JsonValue(false);
        if (consumeLiteral("null")) return JsonValue(nullptr);
        fail("invalid JSON value");
    }

    std::string source_;
    std::size_t position_{};
};

JsonValue readJson(const std::filesystem::path& path) {
    std::ifstream input(path, std::ios::binary);
    if (!input) throw std::runtime_error("could not open JSON file: " + path.string());
    std::string contents((std::istreambuf_iterator<char>(input)), std::istreambuf_iterator<char>());
    if (!input.good() && !input.eof()) throw std::runtime_error("failed reading JSON file: " + path.string());
    return JsonParser(std::move(contents)).parse();
}

int readInteger(const JsonValue& value, const std::string& context) {
    const double number = value.number(context);
    if (std::floor(number) != number || number < 0.0 ||
        number > static_cast<double>(std::numeric_limits<int>::max())) {
        throw std::runtime_error(context + " must be a non-negative integer");
    }
    return static_cast<int>(number);
}

const std::string* optionalFaceTexture(const JsonValue& faces, const std::string& face) {
    const JsonValue* value = faces.find(face);
    return value == nullptr ? nullptr : &value->string("block face texture");
}

std::string requestedFaceName(voxel_meshing::FaceDirection face) {
    using voxel_meshing::FaceDirection;
    switch (face) {
    case FaceDirection::NegativeX:
    case FaceDirection::PositiveX:
    case FaceDirection::NegativeZ:
    case FaceDirection::PositiveZ: return "side";
    case FaceDirection::NegativeY: return "bottom";
    case FaceDirection::PositiveY: return "top";
    }
    throw std::invalid_argument("unknown voxel face direction");
}

} // namespace

BlockTextureAtlas::BlockTextureAtlas(const std::filesystem::path& blockCataloguePath,
                                     const std::filesystem::path& atlasMappingPath,
                                     const std::filesystem::path& atlasImagePath)
    : imagePath_(atlasImagePath) {
    const JsonValue catalogue = readJson(blockCataloguePath);
    const auto& blocks = catalogue.at("blocks", "block catalogue").array("block catalogue.blocks");
    for (const auto& blockValue : blocks) {
        const std::string context = "block catalogue entry";
        const auto idValue = readInteger(blockValue.at("id", context), context + ".id");
        if (idValue > static_cast<int>(std::numeric_limits<std::uint16_t>::max())) {
            throw std::runtime_error("block catalogue ID exceeds uint16 range");
        }
        BlockMaterial material;
        material.name = blockValue.at("name", context).string(context + ".name");
        const std::string renderClass = blockValue.at("render_class", context).string(context + ".render_class");
        material.renderable = renderClass != "none";
        material.transparent = renderClass == "transparent";
        const JsonValue& faces = blockValue.at("faces", context);
        for (std::uint8_t faceIndex = 0; faceIndex < 6U; ++faceIndex) {
            using voxel_meshing::FaceDirection;
            const auto face = static_cast<FaceDirection>(faceIndex);
            const std::string faceName = requestedFaceName(face);
            const std::string* textureName = optionalFaceTexture(faces, faceName);
            if (textureName == nullptr) textureName = optionalFaceTexture(faces, "all");
            if (textureName != nullptr) material.faceTextures[faceIndex] = *textureName;
            if (material.renderable && material.faceTextures[faceIndex].empty()) {
                throw std::runtime_error("renderable block '" + material.name +
                                         "' has no texture mapping for face '" + faceName + "'");
            }
        }
        if (!materials_.emplace(static_cast<std::uint16_t>(idValue), std::move(material)).second) {
            throw std::runtime_error("block catalogue contains a duplicate block ID");
        }
    }

    const JsonValue mapping = readJson(atlasMappingPath);
    columns_ = readInteger(mapping.at("columns", "atlas mapping"), "atlas mapping.columns");
    rows_ = readInteger(mapping.at("rows", "atlas mapping"), "atlas mapping.rows");
    if (columns_ <= 0 || rows_ <= 0 || columns_ > 64 || rows_ > 64) {
        throw std::runtime_error("atlas grid dimensions must each be between 1 and 64");
    }
    const auto& tileObject = mapping.at("tiles", "atlas mapping").object("atlas mapping.tiles");
    for (const auto& entry : tileObject) {
        const int column = readInteger(entry.second.at("column", "atlas tile"), "atlas tile.column");
        const int row = readInteger(entry.second.at("row", "atlas tile"), "atlas tile.row");
        if (column >= columns_ || row >= rows_) {
            throw std::runtime_error("atlas tile '" + entry.first + "' is outside the configured grid");
        }
        tiles_.emplace(entry.first, TileCoordinate{column, row});
    }
    for (const auto& block : materials_) {
        if (!block.second.renderable) continue;
        for (const auto& textureName : block.second.faceTextures) {
            if (tiles_.find(textureName) == tiles_.end()) {
                throw std::runtime_error("atlas mapping is missing texture tile '" + textureName +
                                         "' used by block '" + block.second.name + "'");
            }
        }
    }

    std::error_code error;
    const bool imageExists = std::filesystem::exists(imagePath_, error);
    if (error) throw std::filesystem::filesystem_error("checking atlas image", imagePath_, error);
    if (imageExists) {
        texture_ = std::make_unique<voxel_renderer::Texture>(imagePath_.string(), true);
        imageWidth_ = texture_->width();
        imageHeight_ = texture_->height();
        if (imageWidth_ <= 0 || imageHeight_ <= 0 || imageWidth_ % columns_ != 0 || imageHeight_ % rows_ != 0) {
            throw std::runtime_error("atlas image dimensions must be evenly divisible by the configured columns and rows");
        }
        // The atlas uses tile-local fract() in the shader. Disable mipmaps and
        // clamp the whole image so adjacent cells cannot bleed into each other.
        glBindTexture(GL_TEXTURE_2D, texture_->id());
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_NEAREST);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_BASE_LEVEL, 0);
        glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAX_LEVEL, 0);
        glBindTexture(GL_TEXTURE_2D, 0);
    }
}

bool BlockTextureAtlas::isTransparent(voxel_world::BlockId block) const {
    const auto id = static_cast<std::uint16_t>(block);
    const auto found = materials_.find(id);
    if (found == materials_.end()) throw std::invalid_argument("block ID is absent from the block catalogue");
    return found->second.transparent;
}

std::string BlockTextureAtlas::textureFor(voxel_world::BlockId block,
                                          voxel_meshing::FaceDirection face) const {
    const auto id = static_cast<std::uint16_t>(block);
    const auto found = materials_.find(id);
    if (found == materials_.end()) throw std::invalid_argument("block ID is absent from the block catalogue");
    if (!found->second.renderable) throw std::invalid_argument("non-renderable block has no atlas texture");
    const auto index = static_cast<std::size_t>(face);
    if (index >= 6U) throw std::invalid_argument("unknown voxel face direction");
    return found->second.faceTextures[index];
}

AtlasUvRect BlockTextureAtlas::uvRect(voxel_world::BlockId block,
                                      voxel_meshing::FaceDirection face) const {
    const std::string name = textureFor(block, face);
    const auto found = tiles_.find(name);
    if (found == tiles_.end()) throw std::runtime_error("atlas has no tile named '" + name + "'");

    const float column = static_cast<float>(found->second.column);
    const float row = static_cast<float>(found->second.row);
    const float columns = static_cast<float>(columns_);
    const float rows = static_cast<float>(rows_);
    const float insetU = texture_ ? 0.5f / static_cast<float>(imageWidth_) : 0.0f;
    const float insetV = texture_ ? 0.5f / static_cast<float>(imageHeight_) : 0.0f;

    return {
        column / columns + insetU,
        (rows - row - 1.0f) / rows + insetV,
        (column + 1.0f) / columns - insetU,
        (rows - row) / rows - insetV
    };
}

void BlockTextureAtlas::bind(unsigned int slot) const noexcept {
    if (texture_) texture_->bind(static_cast<GLuint>(slot));
}

} // namespace voxel_application
