#include <iostream>
#include <string>
#include <chrono>
#include <thread>
#include <cstdio>
#include <cstdlib>

#include <unistd.h>
#include <sys/types.h>
#include <sys/wait.h>

using namespace std;

/*
 * Windows -> Linux equivalents used in this program:
 *   GetCurrentProcessId()        -> getpid()
 *   GetModuleFileNameA()         -> /proc/self/exe (readlink) or execv("/proc/self/exe", ...)
 *   CreateProcess()              -> fork() + execv()
 *   Sleep(ms)                    -> this_thread::sleep_for(chrono::milliseconds(ms))
 *   WaitForSingleObject(INFINITE)-> waitpid()
 *   GetExitCodeProcess()         -> WIFEXITED() / WEXITSTATUS()
 *   CloseHandle()                -> not needed (no kernel handles on Linux)
 */

// Simulating child process behavior
void childProcess() {
    cout << "\n=== CHILD PROCESS ===" << endl;
    cout << "Child PID: " << getpid() << endl;
    cout << "Child PPID: " << getppid() << endl;
    cout << "Child is executing..." << endl;

    // Simulate some work
    for (int i = 1; i <= 3; i++) {
        cout << "Child: Working... " << i << "/3" << endl;
        this_thread::sleep_for(chrono::milliseconds(500));
    }

    cout << "Child: Completed execution" << endl;
    cout << "Child: Exiting with status 0" << endl;
}

int main(int argc, char* argv[]) {
    // Check if this is the child process
    if (argc > 1 && string(argv[1]) == "child") {
        childProcess();
        return 0;  // Child exits here
    }

    // PARENT PROCESS CODE
    cout << "====================================" << endl;
    cout << "OS PROCESS CREATION DEMONSTRATION" << endl;
    cout << "====================================" << endl;
    cout << "\nConcepts Demonstrated:" << endl;
    cout << "1. Process Creation (fork + exec)" << endl;
    cout << "2. Parent-Child Relationship" << endl;
    cout << "3. Concurrent Execution" << endl;
    cout << "4. Process Synchronization (waitpid)" << endl;
    cout << "5. Exit Status Communication" << endl;
    cout << "====================================" << endl;

    cout << "\nParent: About to create child process..." << endl;
    cout << "Parent PID: " << getpid() << endl;

    // Flush before fork so the child does not inherit duplicate buffered output
    cout.flush();

    // CREATE NEW PROCESS (analogous to CreateProcess on Windows)
    pid_t pid = fork();
    if (pid < 0) {
        perror("fork");
        return 1;
    }

    if (pid == 0) {
        // CHILD: replace this process image with a fresh copy of this program
        // running with the "child" argument (same idea as CreateProcess).
        char* childArgv[] = { (char*)"Lab3-2", (char*)"child", nullptr };
        execv("/proc/self/exe", childArgv);

        // Only reached if execv() failed
        perror("execv");
        _exit(127);
    }

    // PARENT PROCESS
    cout << "\n=== PARENT PROCESS ===" << endl;
    cout << "Parent PID: " << getpid() << endl;
    cout << "Created child with PID: " << pid << endl;

    // Demonstrate parent can continue executing while the child runs
    cout << "\nParent: Continuing execution while child runs..." << endl;
    for (int i = 1; i <= 3; i++) {
        cout << "Parent: Doing work... " << i << "/3" << endl;
        this_thread::sleep_for(chrono::milliseconds(700));
    }

    // Wait for child process to complete (like WaitForSingleObject in the Windows version)
    cout << "\nParent: Waiting for child process to finish..." << endl;

    int status = 0;
    pid_t done = waitpid(pid, &status, 0);
    if (done < 0) {
        perror("waitpid");
        return 1;
    }

    // Get child's exit status
    if (WIFEXITED(status)) {
        cout << "Parent: Child exited with status " << WEXITSTATUS(status) << endl;
    } else if (WIFSIGNALED(status)) {
        cout << "Parent: Child was terminated by signal " << WTERMSIG(status) << endl;
    }

    cout << "Parent: All done!" << endl;

    cout << "\n====================================" << endl;
    cout << "DEMONSTRATION COMPLETE" << endl;
    cout << "====================================" << endl;

    return 0;
}
