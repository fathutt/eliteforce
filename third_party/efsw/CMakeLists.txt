# Builds SpartanJ/efsw v1.4.1 (MIT) as a static library from third_party/efsw
# without its upstream shared library, test apps, or install targets (ENG-14).

set(EFSW_DIR "${CMAKE_CURRENT_SOURCE_DIR}")

set(EFSW_SOURCES
    "${EFSW_DIR}/src/efsw/Debug.cpp"
    "${EFSW_DIR}/src/efsw/DirectorySnapshot.cpp"
    "${EFSW_DIR}/src/efsw/DirectorySnapshotDiff.cpp"
    "${EFSW_DIR}/src/efsw/DirWatcherGeneric.cpp"
    "${EFSW_DIR}/src/efsw/FileInfo.cpp"
    "${EFSW_DIR}/src/efsw/FileSystem.cpp"
    "${EFSW_DIR}/src/efsw/FileWatcher.cpp"
    "${EFSW_DIR}/src/efsw/FileWatcherCWrapper.cpp"
    "${EFSW_DIR}/src/efsw/FileWatcherGeneric.cpp"
    "${EFSW_DIR}/src/efsw/FileWatcherImpl.cpp"
    "${EFSW_DIR}/src/efsw/Log.cpp"
    "${EFSW_DIR}/src/efsw/Mutex.cpp"
    "${EFSW_DIR}/src/efsw/String.cpp"
    "${EFSW_DIR}/src/efsw/System.cpp"
    "${EFSW_DIR}/src/efsw/Thread.cpp"
    "${EFSW_DIR}/src/efsw/Watcher.cpp"
    "${EFSW_DIR}/src/efsw/WatcherGeneric.cpp"
)

if(WIN32)
    list(APPEND EFSW_SOURCES
        "${EFSW_DIR}/src/efsw/platform/win/FileSystemImpl.cpp"
        "${EFSW_DIR}/src/efsw/platform/win/MutexImpl.cpp"
        "${EFSW_DIR}/src/efsw/platform/win/SystemImpl.cpp"
        "${EFSW_DIR}/src/efsw/platform/win/ThreadImpl.cpp"
        "${EFSW_DIR}/src/efsw/FileWatcherWin32.cpp"
        "${EFSW_DIR}/src/efsw/WatcherWin32.cpp"
    )
else()
    list(APPEND EFSW_SOURCES
        "${EFSW_DIR}/src/efsw/platform/posix/FileSystemImpl.cpp"
        "${EFSW_DIR}/src/efsw/platform/posix/MutexImpl.cpp"
        "${EFSW_DIR}/src/efsw/platform/posix/SystemImpl.cpp"
        "${EFSW_DIR}/src/efsw/platform/posix/ThreadImpl.cpp"
    )
    if(APPLE)
        list(APPEND EFSW_SOURCES
            "${EFSW_DIR}/src/efsw/FileWatcherFSEvents.cpp"
            "${EFSW_DIR}/src/efsw/FileWatcherKqueue.cpp"
            "${EFSW_DIR}/src/efsw/WatcherFSEvents.cpp"
            "${EFSW_DIR}/src/efsw/WatcherKqueue.cpp"
        )
    elseif(CMAKE_SYSTEM_NAME MATCHES "Linux")
        list(APPEND EFSW_SOURCES
            "${EFSW_DIR}/src/efsw/FileWatcherInotify.cpp"
            "${EFSW_DIR}/src/efsw/WatcherInotify.cpp"
        )
    elseif(CMAKE_SYSTEM_NAME MATCHES "FreeBSD")
        list(APPEND EFSW_SOURCES
            "${EFSW_DIR}/src/efsw/FileWatcherKqueue.cpp"
            "${EFSW_DIR}/src/efsw/WatcherKqueue.cpp"
        )
    endif()
endif()

add_library(efsw STATIC ${EFSW_SOURCES})
set_target_properties(efsw PROPERTIES
    POSITION_INDEPENDENT_CODE ON
)
target_include_directories(efsw
    PRIVATE "${EFSW_DIR}/src"
    SYSTEM PUBLIC "${EFSW_DIR}/include"
)

if(MSVC)
    target_compile_definitions(efsw PRIVATE _SCL_SECURE_NO_WARNINGS _CRT_SECURE_NO_WARNINGS)
    target_compile_options(efsw PRIVATE /W0)
else()
    target_compile_options(efsw PRIVATE -w)
endif()

if(APPLE)
    target_link_libraries(efsw PRIVATE "-framework CoreFoundation" "-framework CoreServices")
elseif(NOT WIN32)
    find_package(Threads REQUIRED)
    target_link_libraries(efsw PRIVATE Threads::Threads)
    if(CMAKE_SYSTEM_NAME MATCHES "Linux")
        find_path(EFSW_INOTIFY_H NAMES sys/inotify.h NO_CACHE)
        if(EFSW_INOTIFY_H STREQUAL "EFSW_INOTIFY_H-NOTFOUND")
            target_compile_definitions(efsw PRIVATE EFSW_INOTIFY_NOSYS)
        endif()
    endif()
endif()
