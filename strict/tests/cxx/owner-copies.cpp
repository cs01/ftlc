// A class that frees something itself may not have a copy that the compiler writes: two objects would free it.
#include <cstdlib>
#include <memory>
class [[gsl::Owner(int)]] Shut {
public:
    Shut() = default;
    Shut(const Shut &) = delete;
    Shut &operator=(const Shut &) = delete;
    __unsafe ~Shut() { std::free(p_); }
    int *a1() const { return p_; } // refused
    __unsafe int *a2() const [[clang::lifetimebound]] { return p_; } // accepted
private:
    int *p_ = nullptr;
};
class [[gsl::Owner(int)]] Written { // refused
public:
    Written() = default;
    __unsafe ~Written() { std::free(p_); }
private:
    int *p_ = nullptr;
};
class [[gsl::Owner(int)]] Defaulted { // refused
public:
    Defaulted() = default;
    Defaulted(const Defaulted &) = default;
    Defaulted(Defaulted &&) = delete;
    Defaulted &operator=(const Defaulted &) = delete;
    Defaulted &operator=(Defaulted &&) = delete;
private:
    int *p_ = nullptr;
};
template <class T> class [[gsl::Owner(T)]] Outside {
public:
    Outside() = default;
    Outside(const Outside &) = delete;
    Outside(Outside &&);
    Outside &operator=(const Outside &) = delete;
    __unsafe ~Outside() { std::free(p_); }
private:
    T *p_ = nullptr;
};
template <class T> Outside<T>::Outside(Outside &&) = default; // refused
class [[gsl::Owner(int)]] Hidden { // refused
public:
    Hidden() = default;
    __unsafe ~Hidden() { std::free(reinterpret_cast<void *>(a_)); }
private:
    unsigned long a_ = 0;
};
class [[gsl::Owner(int)]] Whole { // accepted
public:
    Whole() = default;
private:
    std::unique_ptr<int> _Nullable p_;
};
class __unsafe Pointer { // refused
public:
    Pointer() = default;
    Pointer(const Pointer &) = default;
    Pointer &operator=(const Pointer &) = default;
    __unsafe ~Pointer() { std::free(p_); }
private:
    int *p_ = nullptr;
};
