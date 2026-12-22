#include "PrintFinishPolicy.h"
#include <cassert>
#include <cstdio>
int main() {
  unsigned n=0;
  auto ok=[&](){++n;return true;};
  auto bad=[&](){++n;return false;};
  assert(!printfinish::finish(false,ok) && n==0);
  assert(printfinish::finish(true,ok));
  assert(n==unsigned(printfinish::autoZlp));
  assert(printfinish::finish(true,bad)==!printfinish::autoZlp);
  assert(n==2u*unsigned(printfinish::autoZlp));
  std::printf("PASS finish ready/failure with auto ZLP=%u, no send if disabled/unavailable\n",unsigned(printfinish::autoZlp));
}
