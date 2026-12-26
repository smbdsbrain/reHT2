#pragma once

#include <cstddef>
#include <iterator>
#include <type_traits>
#include <utility>

// Non-owning dynamic views used by Enhanced. Containers must outlive the view.
namespace reht2 {
template<class T>
class Span {
public:
    constexpr Span() noexcept = default;
    constexpr Span(T* first, std::size_t n) noexcept : data_(first), size_(n) {}

    template<class Range, class = std::enable_if_t<
        std::is_convertible_v<decltype(std::data(std::declval<Range&>())), T*>>>
    constexpr Span(Range& values) noexcept : Span(std::data(values), std::size(values)) {}

    constexpr T* data() const noexcept { return data_; }
    constexpr std::size_t size() const noexcept { return size_; }
    constexpr bool empty() const noexcept { return size_ == 0; }
    constexpr T* begin() const noexcept { return data_; }
    constexpr T* end() const noexcept { return size_ ? data_ + size_ : data_; }
    constexpr T& operator[](std::size_t i) const noexcept { return data_[i]; }
    constexpr T& front() const noexcept { return data_[0]; }
    constexpr T& back() const noexcept { return data_[size_-1]; }
private:
    T* data_ = nullptr;
    std::size_t size_ = 0;
};
} // namespace reht2
