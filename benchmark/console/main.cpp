// Headless entry point used for benchmarks and bitwise regression tests.
// Runs a solver config (see benchmark/benchmark_texassolver.txt) through CommandLineTool.
#include <QCoreApplication>
#include <exception>
#include <fstream>
#include <iostream>
#include <string>
#include <thread>
#include "include/tools/CommandLineTool.h"

static void printUsage(const char *argv0) {
    std::cerr << "Usage: " << argv0 << " -i <config> [-r <resource_dir>] [-m holdem|shortdeck] [--worker-thread]" << std::endl
              << "  -i, --input_file    solver config file (one command per line)" << std::endl
              << "  -r, --resource_dir  directory containing compairer/ (default ./resources)" << std::endl
              << "  -m, --mode          holdem (default) or shortdeck" << std::endl
              << "  --worker-thread     run on a separate thread that exits afterwards, like the GUI" << std::endl;
}

int main(int argc, char **argv) {
    QCoreApplication app(argc, argv);

    std::string input_file;
    std::string resource_dir = "./resources";
    std::string mode = "holdem";
    bool worker_thread = false;
    for (int i = 1; i < argc; i++) {
        std::string arg = argv[i];
        if ((arg == "-i" || arg == "--input_file") && i + 1 < argc) {
            input_file = argv[++i];
        } else if ((arg == "-r" || arg == "--resource_dir") && i + 1 < argc) {
            resource_dir = argv[++i];
        } else if ((arg == "-m" || arg == "--mode") && i + 1 < argc) {
            mode = argv[++i];
        } else if (arg == "--worker-thread") {
            worker_thread = true;
        } else if (arg == "-h" || arg == "--help") {
            printUsage(argv[0]);
            return 0;
        } else {
            std::cerr << "Unknown or incomplete argument: " << arg << std::endl;
            printUsage(argv[0]);
            return 2;
        }
    }
    if (input_file.empty()) {
        printUsage(argv[0]);
        return 2;
    }
    if (mode != "holdem" && mode != "shortdeck") {
        std::cerr << "Mode must be holdem or shortdeck, got: " << mode << std::endl;
        return 2;
    }
    if (!std::ifstream(input_file)) {
        std::cerr << "Cannot open config file: " << input_file << std::endl;
        return 2;
    }

    int status = 0;
    const auto run = [&]() {
        try {
            CommandLineTool clt(mode, resource_dir);
            clt.execFromFile(input_file);
        } catch (const std::exception &e) {
            std::cerr << "Error: " << e.what() << std::endl;
            status = 1;
        }
    };
    if (worker_thread) {
        // The GUI solves on a thread that exits after each task, together with the OpenMP
        // thread pool it started and the thread-local data of both; this runs that teardown.
        std::thread worker(run);
        worker.join();
    } else {
        run();
    }
    return status;
}
