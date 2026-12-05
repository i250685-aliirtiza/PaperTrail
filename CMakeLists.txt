cmake_minimum_required(VERSION 3.16)
project(PaperTrail LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

set(PAPERTRAIL_SOURCES
    src/main.cpp
    src/shared/Diagnostics.cpp
    src/shared/HashMap.cpp
    src/shared/Hashing.cpp
    src/shared/MemoryTracker.cpp
    src/search/Blocklist.cpp
    src/search/BloomFilter.cpp
    src/search/BPlusTree.cpp
    src/search/FilterExperiment.cpp
    src/search/InvertedIndex.cpp
    src/search/MinHeap.cpp
    src/search/Similarity.cpp
    src/search/Tokenizer.cpp
    src/version/CommitDAG.cpp
    src/version/History.cpp
    src/version/MergeEngine.cpp
    src/version/Operation.cpp
    src/version/StagingQueue.cpp
    src/version/VersionControl.cpp
    src/workspace/CommandShell.cpp
    src/workspace/ContentServices.cpp
    src/workspace/Document.cpp
    src/workspace/EmbedGraph.cpp
    src/workspace/FolderTree.cpp
    src/workspace/LinkGraph.cpp
    src/workspace/OrderStatisticAVL.cpp
    src/workspace/ReferenceGraph.cpp
    src/workspace/Workspace.cpp
)

add_executable(papertrail ${PAPERTRAIL_SOURCES})
target_include_directories(papertrail PRIVATE include src)
if (MSVC)
    target_compile_options(papertrail PRIVATE /W4)
else()
    target_compile_options(papertrail PRIVATE -Wall -Wextra -pedantic)
endif()

add_executable(workspace_checks tests/abdullah/workspace_checks.cpp
    src/workspace/FolderTree.cpp src/shared/HashMap.cpp src/shared/Hashing.cpp)
target_include_directories(workspace_checks PRIVATE include src)

add_executable(graph_checks tests/abdullah/graph_checks.cpp
    src/workspace/LinkGraph.cpp src/workspace/EmbedGraph.cpp
    src/workspace/ReferenceGraph.cpp src/shared/HashMap.cpp src/shared/Hashing.cpp)
target_include_directories(graph_checks PRIVATE include src)
