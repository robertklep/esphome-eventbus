#pragma once

#include "esphome/core/component.h"
#include "esphome/core/automation.h"

#include <iostream>
#include <charconv>
#include <string>
#include <unordered_map>
#include <any>
#include <type_traits>

namespace esphome::eventbus {

class AnyMap {

public:
  using Value = std::any;

private:
  std::unordered_map<std::string, Value> data;

public:
  class ProxyBase {
  protected:
    std::string key;
    const std::unordered_map<std::string, Value>& data;

    inline const Value* get_value() const {
      auto it = data.find(key);
      return it != data.end() ? &it->second : nullptr;
    }

  public:
    ProxyBase(std::string k, const std::unordered_map<std::string, Value>& d) : key(std::move(k)), data(d) {}

    // Existence checking
    bool exists() const {
      return get_value() != nullptr;
    }

    explicit operator bool() const {
      return exists();
    }

    // Type checking
    template<typename T>
    bool is() const {
      auto v = get_value();
      if (! v) return false;

      if constexpr (std::is_same_v<T, const char*>) {
        return std::any_cast<std::string>(v) != nullptr;
      } else if constexpr (std::is_same_v<T, std::string>) {
        return std::any_cast<const char*>(v) != nullptr;
      } else {
        return std::any_cast<T>(v) != nullptr;
      }
    }

    // Default values
    template<typename T>
    static constexpr T default_value() {
      if constexpr (std::is_same_v<T, const char*>) {
        return nullptr;
      } else if constexpr (std::is_same_v<T, std::string>) {
        return "";
      } else if constexpr (std::is_same_v<T, bool>) {
        return false;
      } else if constexpr (std::is_floating_point_v<T>) {
        return T(0);
      } else if constexpr (std::is_integral_v<T>) {
        return T(0);
      }
      return T();
    }

    // Parse numerical values
    template<typename T>
    requires (std::is_arithmetic_v<T> && !std::is_same_v<T, bool>)
    T parse_impl(const std::string& p, T fallback) const {
      T value{};

      const char* first = p.data();
      const char* last  = first + p.size();

      auto [ptr, ec] = std::from_chars(first, last, value);
      if (ec != std::errc{} || ptr != last) {
        return fallback;
      }
      return value;
    }

    // Parse boolean values
    template<typename T>
    requires std::is_same_v<T, bool>
    T parse_impl(const std::string& p, T fallback) const {
      if (!strncasecmp(p.c_str(), "true", 4)) {
        return true;
      } else if (!strncasecmp(p.c_str(), "false", 5)) {
        return false;
      }
      return parse_impl<long long>(p, fallback) != 0;
    }

    // Parse strings
    template<typename T>
    T try_parse(const Value* v, T fallback) const {
      if (auto ptr = std::any_cast<std::string>(v)) {
        return parse_impl<T>(*ptr, fallback);
      }
      return fallback;
    }

    // Value conversion
    template<typename T>
    T as(T fallback = default_value<T>()) const {
      auto v = get_value();
      if (! v) return fallback;

      if (auto ptr = std::any_cast<T>(v)) {
        return *ptr;
      } else if constexpr (std::is_same_v<T, const char*>) {
        if (auto ptr = std::any_cast<std::string>(v)) {
          return ptr->c_str();
        }
        return fallback;
      } else if constexpr (std::is_same_v<T, std::string>) {
        if (auto ptr = std::any_cast<const char*>(v)) {
          return std::string(*ptr);
        } else if (auto ptr = std::any_cast<long long>(v)) {
          return std::to_string(*ptr);
        } else if (auto ptr = std::any_cast<float>(v)) {
          return std::to_string(*ptr);
        } else if (auto ptr = std::any_cast<double>(v)) {
          return std::to_string(*ptr);
        }
        return fallback;
      } else if constexpr (std::is_integral_v<T> && !std::is_same_v<T, bool>) {
        if (auto ptr = std::any_cast<long long>(v)) {
          return static_cast<T>(*ptr);
        }
        return try_parse<T>(v, fallback);
      } else if constexpr (std::is_floating_point_v<T>) {
        return try_parse<T>(v, fallback);
      } else if constexpr (std::is_same_v<T, bool>) {
        if (auto ptr = std::any_cast<bool>(v)) {
          return *ptr;
        }
        return try_parse<T>(v, fallback);
      }

      return fallback;
    }

    // operator|
    template<typename T>
    auto operator|(T&& fallback) const -> std::decay_t<T> {
      using R = std::decay_t<T>;
      return as<R>(std::forward<T>(fallback));
    }

    // Implicit conversion
    template<typename T>
    operator T() const {
      return as<T>();
    }
  };


  // Mutable proxy
  class Proxy : public ProxyBase {
  private:
    std::unordered_map<std::string, Value>& mutable_data;
  public:
    Proxy(std::string k, std::unordered_map<std::string, Value>& d) : ProxyBase(std::move(k), d), mutable_data(d) {}

    // Generic assignment
    template<typename T>
    Proxy& operator=(T v) {
      mutable_data[key] = v;
      return *this;
    }

    Proxy& operator=(Value v) {
      // Cast integral types to long long
      if (! cast_integral_to_ll<
        short, int, long, long long,
        unsigned short, unsigned int, unsigned long,
        unsigned long long>(v)) {

        if (auto ptr = std::any_cast<const char*>(&v)) {
          v = std::string(*ptr);
        }
      }

      mutable_data[key] = std::move(v);
      return *this;
    }

    template<typename T>
    requires (std::is_integral_v<T> && !std::is_same_v<T, bool>)
    Proxy& operator=(T v) {
      mutable_data[key] = static_cast<long long>(v);
      return *this;
    }

    template<typename T>
    requires std::is_same_v<T, const char*>
    Proxy& operator=(T v) {
      mutable_data[key] = std::string(v);
      return *this;
    }

  private:
    template<typename... Ts>
    bool cast_integral_to_ll(std::any& v) {
      return (([&] {
        if (auto ptr = std::any_cast<Ts>(&v)) {
          v = static_cast<long long>(*ptr);
          return true;
        }
        return false;
      }()) || ...);
    }
  };

  // Read-only proxy
  class ConstProxy : public ProxyBase {
  public:
    ConstProxy(std::string k, const std::unordered_map<std::string, Value>& d) : ProxyBase(std::move(k), d) {}
  };

  Proxy operator[](const std::string& key) {
    return Proxy(key, data);
  }

  ConstProxy operator[](const std::string& key) const {
    return ConstProxy(key, data);
  }
};

}
