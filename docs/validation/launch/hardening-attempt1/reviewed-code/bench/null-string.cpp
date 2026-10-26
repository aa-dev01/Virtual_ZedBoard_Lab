#include "bench/launch_report.hpp"
#include <sstream>
int main(){std::ostringstream out;vzlab::bench::quoted_json(out,static_cast<const char*>(nullptr));}
