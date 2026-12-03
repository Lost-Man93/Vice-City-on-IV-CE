/* Force-included before the rain droplet sources (VCCore build). MSVC's <windows.h> defines min and max macros,
 * which upstream calls unqualified; MinGW's does not in C++. These two templates stand in for them. */
#pragma once
template <class A, class B> constexpr auto min(A a, B b) { return b < a ? b : a; }
template <class A, class B> constexpr auto max(A a, B b) { return a < b ? b : a; }
