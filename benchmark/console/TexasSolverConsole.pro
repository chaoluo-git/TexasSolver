# Headless TexasSolver console (QtCore only): runs a solver config file through
# CommandLineTool::execFromFile. Used by the benchmark and regression scripts in
# benchmark/regression/. Build out of tree, for example:
#   mkdir -p build-console && cd build-console
#   qmake /path/to/TexasSolver/benchmark/console/TexasSolverConsole.pro CONFIG+=release
#   make -j8
# Usage: texassolver-console -i <config> [-r <resource_dir>] [-m holdem|shortdeck]

QT = core
# No explicit C++ standard: use the compiler default, like TexasSolverGui.pro.
CONFIG += console
CONFIG -= app_bundle

TARGET = texassolver-console
TEMPLATE = app

ROOT = $$clean_path($$PWD/../..)
INCLUDEPATH += $$ROOT
DEFINES += QT_DEPRECATED_WARNINGS

# OpenMP flags, kept in sync with TexasSolverGui.pro.
macx: {
# Locate libomp: $LIBOMP_PREFIX, then Homebrew (Apple Silicon / Intel), then /usr/local.
LIBOMP_PREFIX = $$(LIBOMP_PREFIX)
isEmpty(LIBOMP_PREFIX):exists(/opt/homebrew/opt/libomp/lib/libomp.dylib): LIBOMP_PREFIX = /opt/homebrew/opt/libomp
isEmpty(LIBOMP_PREFIX):exists(/usr/local/opt/libomp/lib/libomp.dylib): LIBOMP_PREFIX = /usr/local/opt/libomp
isEmpty(LIBOMP_PREFIX): LIBOMP_PREFIX = /usr/local
QMAKE_CXXFLAGS += -Xpreprocessor -fopenmp -I$$LIBOMP_PREFIX/include
LIBS += -L$$LIBOMP_PREFIX/lib -lomp
}

win32: {
# Peak memory for the progress log (GetProcessMemoryInfo), see TexasSolverGui.pro.
SOURCES += $$ROOT/src/runtime/processstats_win.cpp
LIBS += -lpsapi
}

win32-g++: {
CONFIG += c++17
QMAKE_CXXFLAGS += -fopenmp
QMAKE_LFLAGS += -fopenmp
}

win32-msvc*: {
QMAKE_CXXFLAGS += -openmp
QMAKE_LFLAGS += -openmp
}

linux: {
QMAKE_CXXFLAGS += -fopenmp
QMAKE_LFLAGS += -fopenmp
}

QMAKE_CXXFLAGS_RELEASE *= -O2

SOURCES += \
    main.cpp \
    $$ROOT/src/Deck.cpp \
    $$ROOT/src/Card.cpp \
    $$ROOT/src/GameTree.cpp \
    $$ROOT/src/library.cpp \
    $$ROOT/src/compairer/Dic5Compairer.cpp \
    $$ROOT/src/nodes/ActionNode.cpp \
    $$ROOT/src/nodes/ChanceNode.cpp \
    $$ROOT/src/nodes/GameActions.cpp \
    $$ROOT/src/nodes/GameTreeNode.cpp \
    $$ROOT/src/nodes/ShowdownNode.cpp \
    $$ROOT/src/nodes/TerminalNode.cpp \
    $$ROOT/src/ranges/PrivateCards.cpp \
    $$ROOT/src/ranges/PrivateCardsManager.cpp \
    $$ROOT/src/ranges/RiverCombs.cpp \
    $$ROOT/src/ranges/RiverRangeManager.cpp \
    $$ROOT/src/runtime/PokerSolver.cpp \
    $$ROOT/src/solver/BestResponse.cpp \
    $$ROOT/src/solver/CfrSolver.cpp \
    $$ROOT/src/solver/PCfrSolver.cpp \
    $$ROOT/src/solver/Solver.cpp \
    $$ROOT/src/tools/CommandLineTool.cpp \
    $$ROOT/src/tools/GameTreeBuildingSettings.cpp \
    $$ROOT/src/tools/lookup8.cpp \
    $$ROOT/src/tools/PrivateRangeConverter.cpp \
    $$ROOT/src/tools/progressbar.cpp \
    $$ROOT/src/tools/Rule.cpp \
    $$ROOT/src/tools/StreetSetting.cpp \
    $$ROOT/src/tools/utils.cpp \
    $$ROOT/src/trainable/CfrPlusTrainable.cpp \
    $$ROOT/src/trainable/DiscountedCfrTrainable.cpp \
    $$ROOT/src/trainable/DiscountedCfrTrainableHF.cpp \
    $$ROOT/src/trainable/DiscountedCfrTrainableSF.cpp \
    $$ROOT/src/trainable/Trainable.cpp
