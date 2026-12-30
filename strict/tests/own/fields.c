// A field that says only that nothing bounds it still keeps a borrow.
struct node { struct node *_Nullable __unsafe_indexable next; }; // refused
struct owner { int *_Owned _Nullable p; };
