// A library that says in APINotes.apinotes what its headers do not: see ../../api-notes.cpp.
#pragma once
#include <string>
#include <vector>
namespace lib {
const std::string& pick(const std::string& a, const std::string& b);
const std::string& either(const std::string& a, const std::string& b);
int sum(const std::vector<int>& v);
int unlisted(const std::vector<int>& v);
int* find(const std::vector<int>& v);
int* sure(const std::vector<int>& v);
class bag {
public:
    bag();
    ~bag();
    int& get(int i);
    void grow();
    void link(int x);
    void undescribed();
    const std::string& label(const std::string& other) const;
    const std::string& own(const std::string& other) const;
    void raw(int n);
private:
    int* p_ = nullptr;
    std::string s_;
};
class counter {
public:
    counter();
    void add(int n);
private:
    int n_ = 0;
};
class window {
public:
    window();
    void show() const;
private:
    int n_ = 0;
};
class unknown {
public:
    unknown();
    void go();
private:
    int n_ = 0;
};
}
int plain_sum(const std::vector<int>& v);
