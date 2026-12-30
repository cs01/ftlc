// A pointer held by a compound literal that lives as long as the program: it has no name to report.
int *_Nullable *_Nonnull deep = &(int *_Nullable){0}; // refused
int **plain = &(int *){0}; // refused
void inside(void) {
  static int **kept = &(int *){0}; // refused
  (void)kept;
}
