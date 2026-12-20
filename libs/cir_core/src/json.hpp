#pragma once

#include <string>
#include <vector>
#include <map>
#include <memory>
#include <stdexcept>
#include <sstream>
#include <cmath>
#include <initializer_list>

namespace json_ns {

class json {
public:
    enum class Type {
        Null,
        Boolean,
        Number,
        String,
        Array,
        Object
    };

private:
    Type m_type = Type::Null;
    
    union Storage {
        bool boolean;
        double number;
        std::string* str;
        std::vector<json>* arr;
        std::map<std::string, json>* obj;
        Storage() : number(0) {}
        ~Storage() {}
    } m_storage;
    
    void clear() {
        switch (m_type) {
            case Type::String:
                delete m_storage.str;
                break;
            case Type::Array:
                delete m_storage.arr;
                break;
            case Type::Object:
                delete m_storage.obj;
                break;
            default:
                break;
        }
        m_type = Type::Null;
        m_storage.number = 0;
    }

public:
    // Constructors
    json() : m_type(Type::Null) {
        m_storage.number = 0;
    }
    
    json(std::nullptr_t) : json() {}
    
    json(bool value) : m_type(Type::Boolean) {
        m_storage.boolean = value;
    }
    
    json(int value) : m_type(Type::Number) {
        m_storage.number = static_cast<double>(value);
    }
    
    json(long value) : m_type(Type::Number) {
        m_storage.number = static_cast<double>(value);
    }
    
    json(long long value) : m_type(Type::Number) {
        m_storage.number = static_cast<double>(value);
    }
    
    json(unsigned value) : m_type(Type::Number) {
        m_storage.number = static_cast<double>(value);
    }
    
    json(unsigned long value) : m_type(Type::Number) {
        m_storage.number = static_cast<double>(value);
    }
    
    json(float value) : m_type(Type::Number) {
        m_storage.number = static_cast<double>(value);
    }
    
    json(double value) : m_type(Type::Number) {
        m_storage.number = value;
    }
    
    json(const char* value) : m_type(Type::String) {
        m_storage.str = new std::string(value);
    }
    
    json(const std::string& value) : m_type(Type::String) {
        m_storage.str = new std::string(value);
    }
    
    json(std::string&& value) : m_type(Type::String) {
        m_storage.str = new std::string(std::move(value));
    }
    
    // Initializer list for arrays
    json(std::initializer_list<json> init) : m_type(Type::Array) {
        m_storage.arr = new std::vector<json>(init);
    }
    
    // Copy constructor
    json(const json& other) : m_type(other.m_type) {
        switch (m_type) {
            case Type::Boolean:
                m_storage.boolean = other.m_storage.boolean;
                break;
            case Type::Number:
                m_storage.number = other.m_storage.number;
                break;
            case Type::String:
                m_storage.str = new std::string(*other.m_storage.str);
                break;
            case Type::Array:
                m_storage.arr = new std::vector<json>(*other.m_storage.arr);
                break;
            case Type::Object:
                m_storage.obj = new std::map<std::string, json>(*other.m_storage.obj);
                break;
            default:
                m_storage.number = 0;
                break;
        }
    }
    
    // Move constructor
    json(json&& other) noexcept : m_type(other.m_type), m_storage(other.m_storage) {
        other.m_type = Type::Null;
        other.m_storage.number = 0;
    }
    
    // Destructor
    ~json() {
        clear();
    }
    // Assignment operators
    json& operator=(const json& other) {
        if (this != &other) {
            clear();
            m_type = other.m_type;
            switch (m_type) {
                case Type::Boolean:
                    m_storage.boolean = other.m_storage.boolean;
                    break;
                case Type::Number:
                    m_storage.number = other.m_storage.number;
                    break;
                case Type::String:
                    m_storage.str = new std::string(*other.m_storage.str);
                    break;
                case Type::Array:
                    m_storage.arr = new std::vector<json>(*other.m_storage.arr);
                    break;
                case Type::Object:
                    m_storage.obj = new std::map<std::string, json>(*other.m_storage.obj);
                    break;
                default:
                    m_storage.number = 0;
                    break;
            }
        }
        return *this;
    }
    
    json& operator=(json&& other) noexcept {
        if (this != &other) {
            clear();
            m_type = other.m_type;
            m_storage = other.m_storage;
            other.m_type = Type::Null;
            other.m_storage.number = 0;
        }
        return *this;
    }
    // Type queries
    Type type() const { return m_type; }
    bool is_null() const { return m_type == Type::Null; }
    bool is_boolean() const { return m_type == Type::Boolean; }
    bool is_number() const { return m_type == Type::Number; }
    bool is_string() const { return m_type == Type::String; }
    bool is_array() const { return m_type == Type::Array; }
    bool is_object() const { return m_type == Type::Object; }
    // Object operations
    bool contains(const std::string& key) const {
        if (m_type != Type::Object) return false;
        return m_storage.obj->find(key) != m_storage.obj->end();
    }
    
    json& at(const std::string& key) {
        if (m_type != Type::Object) {
            throw std::runtime_error("json::at() called on non-object");
        }
        auto it = m_storage.obj->find(key);
        if (it == m_storage.obj->end()) {
            throw std::runtime_error("json::at() key not found: " + key);
        }
        return it->second;
    }
    
    const json& at(const std::string& key) const {
        if (m_type != Type::Object) {
            throw std::runtime_error("json::at() called on non-object");
        }
        auto it = m_storage.obj->find(key);
        if (it == m_storage.obj->end()) {
            throw std::runtime_error("json::at() key not found: " + key);
        }
        return it->second;
    }
    
    json& operator[](const std::string& key) {
        if (m_type == Type::Null) {
            clear();
            m_type = Type::Object;
            m_storage.obj = new std::map<std::string, json>();
        }
        if (m_type != Type::Object) {
            throw std::runtime_error("json::operator[] called on non-object");
        }
        return (*m_storage.obj)[key];
    }
    
    json& operator[](const char* key) {
        return operator[](std::string(key));
    }
    // Array operations
    json& operator[](size_t index) {
        if (m_type != Type::Array) {
            throw std::runtime_error("json::operator[] called on non-array");
        }
        if (index >= m_storage.arr->size()) {
            throw std::runtime_error("json::operator[] index out of range");
        }
        return (*m_storage.arr)[index];
    }
    
    const json& operator[](size_t index) const {
        if (m_type != Type::Array) {
            throw std::runtime_error("json::operator[] called on non-array");
        }
        if (index >= m_storage.arr->size()) {
            throw std::runtime_error("json::operator[] index out of range");
        }
        return (*m_storage.arr)[index];
    }
    
    size_t size() const {
        if (m_type == Type::Array) return m_storage.arr->size();
        if (m_type == Type::Object) return m_storage.obj->size();
        return 0;
    }
    
    void push_back(const json& value) {
        if (m_type == Type::Null) {
            clear();
            m_type = Type::Array;
            m_storage.arr = new std::vector<json>();
        }
        if (m_type != Type::Array) {
            throw std::runtime_error("json::push_back() called on non-array");
        }
        m_storage.arr->push_back(value);
    }
    
    void push_back(json&& value) {
        if (m_type == Type::Null) {
            clear();
            m_type = Type::Array;
            m_storage.arr = new std::vector<json>();
        }
        if (m_type != Type::Array) {
            throw std::runtime_error("json::push_back() called on non-array");
        }
        m_storage.arr->push_back(std::move(value));
    }


template<typename T>
T value(const std::string& key, T default_value) const {
    if (m_type != Type::Object)
        return default_value;

    auto it = m_storage.obj->find(key);
    if (it == m_storage.obj->end())
        return default_value;

    return it->second.template get<T>();
}






    // get<T>() specializations
   
         template<typename T>
    T get() const;
    // value() with default
    // After the json class closes, add these specializations:

    // Iterator support for range-based for
    using iterator = std::vector<json>::iterator;
    using const_iterator = std::vector<json>::const_iterator;

    iterator begin() {
        if (m_type != Type::Array) throw std::runtime_error("Not an array");
        return m_storage.arr->begin();
    }

    iterator end() {
        if (m_type != Type::Array) throw std::runtime_error("Not an array");
        return m_storage.arr->end();
    }

    const_iterator begin() const {
        if (m_type != Type::Array) throw std::runtime_error("Not an array");
        return m_storage.arr->begin();
    }

    const_iterator end() const {
        if (m_type != Type::Array) throw std::runtime_error("Not an array");
        return m_storage.arr->end();
    }

    // Array element access by index
    json& at(size_t index) {
        if (m_type != Type::Array) throw std::runtime_error("Not an array");
        return m_storage.arr->at(index);
    }

    const json& at(size_t index) const {
        if (m_type != Type::Array) throw std::runtime_error("Not an array");
        return m_storage.arr->at(index);
    }
   

    // Factory methods
    static json array() {
        json j;
        j.clear();
        j.m_type = Type::Array;
        j.m_storage.arr = new std::vector<json>();
        return j;
    }
    
    static json array(std::initializer_list<json> init) {
        return json(init);
    }
    
    static json object() {
        json j;
        j.clear();
        j.m_type = Type::Object;
        j.m_storage.obj = new std::map<std::string, json>();
        return j;
    }
    
    // Serialization
    std::string dump(int indent = -1, int current_indent = 0) const {
        std::ostringstream oss;
        
        switch (m_type) {
            case Type::Null:
                oss << "null";
                break;
                
            case Type::Boolean:
                oss << (m_storage.boolean ? "true" : "false");
                break;
                
            case Type::Number:
                if (std::isfinite(m_storage.number)) {
                    if (m_storage.number == static_cast<long long>(m_storage.number)) {
                        oss << static_cast<long long>(m_storage.number);
                    } else {
                        oss << m_storage.number;
                    }
                } else {
                    oss << "null";
                }
                break;
                
            case Type::String:
                oss << '"';
                for (char c : *m_storage.str) {
                    switch (c) {
                        case '"': oss << "\\\""; break;
                        case '\\': oss << "\\\\"; break;
                        case '\b': oss << "\\b"; break;
                        case '\f': oss << "\\f"; break;
                        case '\n': oss << "\\n"; break;
                        case '\r': oss << "\\r"; break;
                        case '\t': oss << "\\t"; break;
                        default: oss << c; break;
                    }
                }
                oss << '"';
                break;
            case Type::Array: {
                oss << '[';
                bool first = true;
                for (const auto& item : *m_storage.arr) {
                    if (!first) oss << ',';
                    if (indent >= 0) {
                        oss << '\n' << std::string((current_indent + indent), ' ');
                    }oss << item.dump(indent, current_indent + indent);
                    first = false;
                }
                if (indent >= 0 && !m_storage.arr->empty()) {
                    oss << '\n' << std::string(current_indent, ' ');
                }
                oss << ']';
                break;
            }
            case Type::Object: {
                oss << '{';
                bool first = true;
                for (const auto& [key, value] : *m_storage.obj) {
                    if (!first) oss << ',';
                    if (indent >= 0) {
                        oss << '\n' << std::string((current_indent + indent), ' ');
                    }
                    oss << '"' << key << "\":";
                    if (indent >= 0) oss << ' ';
                    oss << value.dump(indent, current_indent + indent);
                    first = false;
                }
                if (indent >= 0 && !m_storage.obj->empty()) {
                    oss << '\n' << std::string(current_indent, ' ');
                }
                oss << '}';
                break;
            }}
        
        return oss.str();}
    // Parser
    static json parse(const std::string& str) {
        size_t pos = 0;
        return parse_value(str, pos);
    }

  
private:
    static void skip_whitespace(const std::string& str, size_t& pos) {
        while (pos < str.size() && std::isspace(str[pos])) {
            ++pos;
        }
    }
    
    static json parse_value(const std::string& str, size_t& pos) {
        skip_whitespace(str, pos);
        
        if (pos >= str.size()) {
            throw std::runtime_error("Unexpected end of JSON");
        }
        
        char c = str[pos];
        
        if (c == 'n') return parse_null(str, pos);
        if (c == 't' || c == 'f') return parse_boolean(str, pos);
        if (c == '"') return parse_string(str, pos);
        if (c == '[') return parse_array(str, pos);
        if (c == '{') return parse_object(str, pos);
        if (c == '-' || std::isdigit(c)) return parse_number(str, pos);
        
        throw std::runtime_error("Invalid JSON value");
    }
    
    static json parse_null(const std::string& str, size_t& pos) {
        if (str.substr(pos, 4) == "null") {
            pos += 4;
            return json();
        }
        throw std::runtime_error("Invalid null value");
    }
    
    static json parse_boolean(const std::string& str, size_t& pos) {
        if (str.substr(pos, 4) == "true") {
            pos += 4;
            return json(true);
        }
        if (str.substr(pos, 5) == "false") {
            pos += 5;
            return json(false);
        }
        throw std::runtime_error("Invalid boolean value");
    }
    static json parse_number(const std::string& str, size_t& pos) {
        size_t start = pos;
        
        if (str[pos] == '-') ++pos;
        
        if (!std::isdigit(str[pos])) {
            throw std::runtime_error("Invalid number");
        }
        
        while (pos < str.size() && std::isdigit(str[pos])) ++pos;
        
        if (pos < str.size() && str[pos] == '.') {
            ++pos;
            while (pos < str.size() && std::isdigit(str[pos])) ++pos;
        }
        
        if (pos < str.size() && (str[pos] == 'e' || str[pos] == 'E')) {
            ++pos;
            if (pos < str.size() && (str[pos] == '+' || str[pos] == '-')) ++pos;
            while (pos < str.size() && std::isdigit(str[pos])) ++pos;
        }
        
        std::string num_str = str.substr(start, pos - start);
        return json(std::stod(num_str));
    }
    
    static json parse_string(const std::string& str, size_t& pos) {
        if (str[pos] != '"') {
            throw std::runtime_error("Expected '\"'");
        }
        ++pos;
        
        std::string result;
        while (pos < str.size() && str[pos] != '"') {
            if (str[pos] == '\\') {
                ++pos;
                if (pos >= str.size()) throw std::runtime_error("Unexpected end in string");
                
                switch (str[pos]) {
                    case '"': result += '"'; break;
                    case '\\': result += '\\'; break;
                    case '/': result += '/'; break;
                    case 'b': result += '\b'; break;
                    case 'f': result += '\f'; break;
                    case 'n': result += '\n'; break;
                    case 'r': result += '\r'; break;
                    case 't': result += '\t'; break;
                    default: throw std::runtime_error("Invalid escape sequence");
                }
                ++pos;
            } else {
                result += str[pos++];
            }
        }
        
        if (pos >= str.size()) throw std::runtime_error("Unterminated string");
        ++pos; // skip closing '"'
        
        return json(result);
    }
    
    static json parse_array(const std::string& str, size_t& pos) {
        if (str[pos] != '[') throw std::runtime_error("Expected '['");
        ++pos;
        
        json result = json::array();
        skip_whitespace(str, pos);
        
        if (pos < str.size() && str[pos] == ']') {
            ++pos;
            return result;
        }
        
        while (true) {
            result.push_back(parse_value(str, pos));
            skip_whitespace(str, pos);
            
            if (pos >= str.size()) throw std::runtime_error("Unexpected end in array");
            
            if (str[pos] == ']') {
                ++pos;
                break;
            }
            
            if (str[pos] != ',') throw std::runtime_error("Expected ',' or ']'");
            ++pos;
            skip_whitespace(str, pos);
        }
        
        return result;
    }
    
    static json parse_object(const std::string& str, size_t& pos) {
        if (str[pos] != '{') throw std::runtime_error("Expected '{'");
        ++pos;
        
        json result = json::object();
        skip_whitespace(str, pos);
        
        if (pos < str.size() && str[pos] == '}') {
            ++pos;
            return result;
        }
        
        while (true) {
            skip_whitespace(str, pos);
            
            if (str[pos] != '"') throw std::runtime_error("Expected string key");
            json key_json = parse_string(str, pos);
            std::string key = key_json.get<std::string>();
            
            skip_whitespace(str, pos);
            if (pos >= str.size() || str[pos] != ':') throw std::runtime_error("Expected ':'");
            ++pos;
            result[key] = parse_value(str, pos);
            skip_whitespace(str, pos);
            
            if (pos >= str.size()) throw std::runtime_error("Unexpected end in object");
            
            if (str[pos] == '}') {
                ++pos;
                break;
            }
            
            if (str[pos] != ',') throw std::runtime_error("Expected ',' or '}'");
            ++pos;}
        
        return result;
    }
};
template<typename T>
T json::get() const {
    if constexpr (std::is_same_v<T, std::string>) {
        if (m_type == Type::String)
            return *m_storage.str;
        throw std::runtime_error("Cannot convert to string");
    }
}
 
      template<>
    inline const char* json::get<const char*>() const {
        if (m_type == Type::String) return m_storage.str->c_str();
        throw std::runtime_error("Cannot convert to const char*");
    }

  template<>
    inline bool json::get<bool>() const {
        if (m_type == Type::Boolean) return m_storage.boolean;
        if (m_type == Type::Number) return m_storage.number != 0;
        throw std::runtime_error("Cannot convert to bool");
    }

    template<>
    inline int json::get<int>() const {
        if (m_type == Type::Number) return static_cast<int>(m_storage.number);
        throw std::runtime_error("Cannot convert to int");
    }
   


  
    template<>
    inline long json::get<long>() const {
        if (m_type == Type::Number) return static_cast<long>(m_storage.number);
        throw std::runtime_error("Cannot convert to long");
    }

    template<>
    inline long long json::get<long long>() const {
        if (m_type == Type::Number) return static_cast<long long>(m_storage.number);
        throw std::runtime_error("Cannot convert to long long");
    }

    template<>
    inline unsigned json::get<unsigned>() const {
        if (m_type == Type::Number) return static_cast<unsigned>(m_storage.number);
        throw std::runtime_error("Cannot convert to unsigned");
    }

    template<>
    inline float json::get<float>() const {
        if (m_type == Type::Number) return static_cast<float>(m_storage.number);
        throw std::runtime_error("Cannot convert to float");
    }

    template<>
    inline double json::get<double>() const {
        if (m_type == Type::Number) return m_storage.number;
        throw std::runtime_error("Cannot convert to double");
    }
     inline std::istream& operator>>(std::istream& is, json_ns::json& j) {
        std::string content((std::istreambuf_iterator<char>(is)), 
                            std::istreambuf_iterator<char>());
        j = json_ns::json::parse(content);
        return is;
    }
template<>
inline std::vector<json> json::get<std::vector<json>>() const
{
    if (m_type != Type::Array)
        throw std::runtime_error("Cannot convert to std::vector<json>");
    return *m_storage.arr;               // بازگشت یک کپی
}

// نسخهٔ مرجع ثابت (بدون کپی)
template<>
inline const std::vector<json>& json::get<const std::vector<json>&>() const
{
    if (m_type != Type::Array)
        throw std::runtime_error("Cannot convert to std::vector<json>");
    return *m_storage.arr;
}

} // namespace json_ns
using json = json_ns::json;   // ✅ now unambiguous