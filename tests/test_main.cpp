#include "test_framework.hpp"

#include <cstdlib>
#include <ctime>

int main() {
    std::srand(static_cast<unsigned>(std::time(nullptr)));
    return fileserver::test::run_all();
}
