// MIT License, see LICENSE
// --strict on C++ input: the part of Parser declared for Safe C++'s rules
// (included inside the class by parser_impl.h).

    // Methods nothing calls are checked too.
    bool strict_cxx_unused();
    void strict_cxx_function(Func* f, Stmt* body);
    void strict_cxx_dump(const Func* f, const Stmt* body) const;
    friend struct CxxTypes;
    friend struct CxxFlow;
