// The library that DynamicLibrary_test.cpp loads. Its functions only have extern "C", like the ones of the users.
#include <stdexcept>

extern "C" int GetAnswer() { return 42; }
extern "C" void ThrowError() { throw std::invalid_argument("error of the library"); }
