// FASTag and libOpenMS must link the same C++ runtime. If they do not (macOS: one of them was configured outside the
// activated conda environment and links the system's libc++), each has its own std::cout, and OpenMS's LogSinkGuard
// on ours does nothing: gz_input_cli_test then sees two "FASTag took" lines.
#include <OpenMS/CONCEPT/LogStream.h>

#include <iostream>

int main()
{
  if (OpenMS::getGlobalLogInfo().hasStream(std::cout)) return 0;
  std::cerr << "FAIL: FASTag and OpenMS link different C++ runtimes, so each has its own std::cout.\n"
               "Activate the conda environment, then configure into an empty build directory (BUILDING.md, section 1).\n";
  return 1;
}
