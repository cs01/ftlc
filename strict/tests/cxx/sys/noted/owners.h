// Owner classes that keep a view in a base, and functions the program defines: see ../../found-owner-bases.cpp.
#pragma once
#include <string>
#include <string_view>
struct [[gsl::Pointer]] Bytes {
    const char* data = nullptr;
    unsigned long size = 0;
    unsigned long count() const { return size; }
};
class [[gsl::Owner(char)]] InPrivate : private Bytes {
    friend void resize(InPrivate&);
    friend void as_base(InPrivate&);
    friend unsigned long count_of(const InPrivate&);
public:
    InPrivate() = default;
    using Bytes::count;
    unsigned long length() const { return size; }
};
class [[gsl::Owner(char)]] InFinal final : protected Bytes {
    friend void shrink(InFinal&);
public:
    InFinal() = default;
};
class [[gsl::Owner(char)]] InProtected : protected Bytes {
public:
    InProtected() = default;
};
class [[gsl::Owner(char)]] InField {
    Bytes view_;
public:
    InField() = default;
};
class AddsPointer : public InField {
    const int* raw_ = nullptr;
};
class AddsNumber : public InField {
    int n_ = 0;
};
int from_program(int n);
std::string_view name_from_program(int n);
int fine_from_program(int n);
