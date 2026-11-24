// Minimal application used by the end-to-end tests. With --wait (anywhere in the arguments) it
// stays alive until killed: the tests use it to check running-application handling and relaunch.
#include <chrono>
#include <cstring>
#include <iostream>
#include <thread>

int main(int argc, char** argv)
{
    for (int i = 1; i < argc; ++i) {
        if (std::strcmp(argv[i], "--wait") == 0) {
            std::this_thread::sleep_for(std::chrono::minutes(5));
            return 0;
        }
    }
    std::cout << "CyInstaller sample application\n";
    return 0;
}
