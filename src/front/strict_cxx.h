// MIT License, see LICENSE
// --strict on C++ input: the part of Parser declared for Safe C++'s rules
// (included inside the class by parser_impl.h).

    // Methods nothing calls are checked too.
    bool strict_cxx_unused();
    void strict_cxx_function(Func* f, Stmt* body);
    // Whether statements the front end puts before this function's body say what its variables refer to; it is then checked with them.
    bool strict_cxx_library() const;
    bool strict_cxx_prologue() const { return fn_->is_ctor || (fn_->cls && generic_lambdas_.contains(fn_->cls->sd)); }
    void strict_cxx_dump(const Func* f, const Stmt* body) const;
    friend struct Ftl::CxxTypes;
    friend struct Ftl::CxxFlow;
    friend struct Ftl::CxxRules;
    friend struct Ftl::CxxClassRules;
    Vec<const StructDef*> strict_cxx_made_; // the unit's own classes, as they are finished
    Vec<Type*> strict_cxx_made_types_; // the same classes
    struct StrictCapture {
        const Var* var;
        const Type* field;
        bool by_ref, renamed; // renamed: [x = e], or a structured binding
    };
    UnorderedMap<const StructDef*, Vec<StrictCapture>> strict_cxx_captures_; // what each lambda captures, as written
    // Whether v is what an init-capture of a lambda around here names.
    bool strict_cxx_renamed(const Var* v) const {
        return const_cast<Var*>(v)->bf() || any_of(lambdas_, [v](const LambdaCtx* L) { return any_of(L->init_exprs, [v](const auto& x) { return x.first == v; }); });
    }
    usize strict_cxx_inits_ = 0; // how many of them had their field initializers parsed
    UnorderedSet<u64> strict_cxx_told_; // borrows with an error that shows them, so that -Witerator-invalidation does not say it again
    void strict_cxx_classes();
    void strict_cxx_cast(Tok how, const Type* to, const Expr* e, SrcLoc loc);
    void strict_cxx_globals();
    void strict_cxx_owner_call(const Expr* obj, StringView name, const Vec<Expr*>& args, SrcLoc loc);
    void strict_cxx_list(const Type* element, const Expr* list, SrcLoc loc);
    void strict_cxx_aggregate(const Expr* obj, SrcLoc loc);
    void strict_cxx_member(const Expr* obj, const Field* f, SrcLoc loc);
    bool strict_cxx_own_code(const StructDef* sd) const;
    void strict_cxx_to_base(const StructDef* from, const StructDef* to, SrcLoc loc);
    void strict_cxx_defined(const Var* v);
    void strict_cxx_function_type(const Type* sig, SrcLoc loc);
    void strict_cxx_hooked(bool swap, const Vec<Expr*>& args, SrcLoc loc);
    void strict_cxx_format(const Vec<Expr*>& args, usize fmt, SrcLoc loc);
    void strict_cxx_instance(usize pattern, SrcLoc loc);
    void strict_cxx_moved(const Expr* v);
    void strict_cxx_taken(const Expr* x, SrcLoc loc);
    void strict_cxx_function_try(SrcLoc loc);
    void strict_cxx_address(const Expr* e, usize amp);
    void strict_cxx_named(const Func* f, SrcLoc loc);
    void strict_cxx_index(Expr*& l, Expr*& r, SrcLoc loc);
    void strict_cxx_binary(ExprKind op, const Expr* l, const Expr* r, SrcLoc loc);
