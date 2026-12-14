# The iPhone app (iPhone plan, batch 1; the steps: docs/dev/ios.md). CMakeLists.txt includes this when
# CMAKE_SYSTEM_NAME is iOS, after the engine's libraries (easycz, msfa, eurorack, apotheca_engine), and stops there.
#
#   cmake -S . -B build-ios -G Xcode -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_ARCHITECTURES=arm64 \
#         -DAPOTHECA_BUNDLE_ID=com.yourname.apotheca [-DAPOTHECA_TEAM=ABCDE12345]
#   open build-ios/apotheca.xcodeproj
#
# What it makes: one app, "Apotheca", from every app/*.cpp (as scripts/build-handheld.sh takes them: nothing to keep
# in step) and app/ios/*.mm, linked with SDL2 built here from its own source.
#
# SDL2: release 2.32.10, fetched by CMake from SDL's own GitHub release (the tarball, checked against its SHA-256) and
# built as a subproject, static, with SDL2main (its UIKit main(), which calls the program's). A copy already on the
# Mac is used with -DFETCHCONTENT_SOURCE_DIR_SDL2=/path/to/SDL2-2.32.10 (no network then).
cmake_minimum_required(VERSION 3.24) # (SDL2 links Apple's frameworks through $<LINK_LIBRARY:FRAMEWORK,...>)
enable_language(OBJC)
enable_language(OBJCXX)

set(APOTHECA_BUNDLE_ID "com.example.apotheca" CACHE STRING "The app's bundle id: one of your own, reverse-DNS (docs/dev/ios.md)")
set(APOTHECA_TEAM "" CACHE STRING "Your Apple developer team id (ten letters and numbers); empty: pick the team in Xcode")
set(CMAKE_XCODE_GENERATE_SCHEME ON)

# ---- SDL2 -------------------------------------------------------------------------------------------------------
include(FetchContent)
set(SDL_SHARED OFF CACHE BOOL "" FORCE)
set(SDL_STATIC ON CACHE BOOL "" FORCE)
set(SDL_TEST OFF CACHE BOOL "" FORCE)
set(SDL_TESTS OFF CACHE BOOL "" FORCE)
# No HIDAPI: on iOS it reaches controllers through CoreBluetooth, which asks the player for Bluetooth and needs a
# usage string; the clip-on controller comes through Apple's GameController (MFi) without it.
set(SDL_HIDAPI OFF CACHE BOOL "" FORCE)
set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
# SDL's configure checks compile small programs; built as libraries they are never linked or signed (an iOS
# program cannot be, before a team is picked).
set(CMAKE_TRY_COMPILE_TARGET_TYPE STATIC_LIBRARY)
FetchContent_Declare(SDL2
  URL https://github.com/libsdl-org/SDL/releases/download/release-2.32.10/SDL2-2.32.10.tar.gz
  URL_HASH SHA256=5f5993c530f084535c65a6879e9b26ad441169b3e25d789d83287040a9ca5165
  DOWNLOAD_EXTRACT_TIMESTAMP TRUE
  # A newer iOS SDK will not launch an app without the UIScene life cycle, which SDL2 never got (SDL3 did).
  # The patch backports it: ios/sdl2-uiscene.patch, docs/dev/ios.md.
  # Applied once: a reconfigure finds it already in and leaves it.
  PATCH_COMMAND sh -c "patch -p1 -R -s -f --dry-run -i '${CMAKE_SOURCE_DIR}/ios/sdl2-uiscene.patch' >/dev/null || patch -p1 -i '${CMAKE_SOURCE_DIR}/ios/sdl2-uiscene.patch'")
FetchContent_MakeAvailable(SDL2)

# ---- the app ----------------------------------------------------------------------------------------------------
file(GLOB APOTHECA_PHONE_SOURCES CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/app/*.cpp ${CMAKE_SOURCE_DIR}/app/ios/*.mm)
set(APOTHECA_FONT ${CMAKE_SOURCE_DIR}/assets/fonts/routed-gothic-narrow.ttf)
set(APOTHECA_ASSETS ${CMAKE_SOURCE_DIR}/ios/Assets.xcassets)
add_executable(Apotheca MACOSX_BUNDLE ${APOTHECA_PHONE_SOURCES} ${APOTHECA_FONT} ${APOTHECA_ASSETS})
target_include_directories(Apotheca PRIVATE ${CMAKE_SOURCE_DIR}/app ${CMAKE_SOURCE_DIR}/third_party)
target_link_libraries(Apotheca PRIVATE apotheca_engine SDL2::SDL2main SDL2::SDL2-static
  "$<LINK_LIBRARY:FRAMEWORK,AVFoundation>" "$<LINK_LIBRARY:FRAMEWORK,Foundation>" "$<LINK_LIBRARY:FRAMEWORK,UIKit>")
target_compile_options(Apotheca PRIVATE -Wall -Wextra -Wno-missing-field-initializers)
set_source_files_properties(${CMAKE_SOURCE_DIR}/app/text.cpp PROPERTIES COMPILE_OPTIONS "-Wno-unused-function")
set_source_files_properties(${CMAKE_SOURCE_DIR}/app/version.cpp PROPERTIES
  COMPILE_DEFINITIONS "APOTHECA_VERSION=\"${APOTHECA_CHANGES}\";APOTHECA_BUILT=\"${APOTHECA_BUILT}\"")
set_source_files_properties(${CMAKE_SOURCE_DIR}/app/ios/ios_platform.mm PROPERTIES COMPILE_OPTIONS "-fobjc-arc")
# The lettering at the bundle's top (text.cpp's loadFontFile looks beside the program), and the asset catalogue
# (the icon slot, the launch screen's colour).
set_target_properties(Apotheca PROPERTIES RESOURCE "${APOTHECA_FONT};${APOTHECA_ASSETS}")

configure_file(${CMAKE_SOURCE_DIR}/ios/Info.plist.in ${CMAKE_BINARY_DIR}/ios/Info.plist @ONLY)
set_target_properties(Apotheca PROPERTIES
  OUTPUT_NAME "Apotheca"
  MACOSX_BUNDLE_INFO_PLIST ${CMAKE_BINARY_DIR}/ios/Info.plist
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${APOTHECA_BUNDLE_ID}"
  XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${APOTHECA_TEAM}"
  XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
  XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "Apple Development"
  XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1"
  XCODE_ATTRIBUTE_IPHONEOS_DEPLOYMENT_TARGET "${CMAKE_OSX_DEPLOYMENT_TARGET}"
  XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "AppIcon"
  XCODE_ATTRIBUTE_CLANG_ENABLE_OBJC_ARC "YES"
  XCODE_ATTRIBUTE_ENABLE_USER_SCRIPT_SANDBOXING "NO"
  XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
  XCODE_ATTRIBUTE_GCC_OPTIMIZATION_LEVEL[variant=Release] "3"
  XCODE_ATTRIBUTE_GCC_OPTIMIZATION_LEVEL[variant=RelWithDebInfo] "3")

# What the port ships beside the program, put in the bundle beside it: the chord packs (copied into Documents on the
# first start, places.cpp) and the licences of the code and lettering built in. They are the target's own resources
# (MACOSX_PACKAGE_LOCATION: Xcode's Copy Files phase, so they are in the bundle before it is signed). A POST_BUILD copy
# to $<TARGET_BUNDLE_DIR> did not work with the Xcode generator: the path kept a literal ${EFFECTIVE_PLATFORM_NAME},
# and the packs landed in a folder of that name beside the app, not in it (seen on GitHub's Mac, 2026-12-03).
file(GLOB APOTHECA_CHORD_PACKS CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/assets/chords/*.json)
set(APOTHECA_LICENCE_DIR ${CMAKE_BINARY_DIR}/ios/licences)
set(APOTHECA_LICENCES)
foreach(pair
    "third_party/easycz/LICENSE|phazed-engine-LICENSE.txt"
    "third_party/easycz/THIRD_PARTY_LICENSES.md|phazed-engine-third-party.md"
    "assets/fonts/routed-gothic-LICENSE.txt|routed-gothic-LICENSE.txt"
    "third_party/msfa/LICENSE|fm6-core-msfa-LICENSE.txt"
    "third_party/eurorack/LICENSE|weave-models-LICENSE.txt"
    "third_party/signalsmith/LICENSE-stretch.txt|signalsmith-stretch-LICENSE.txt"
    "third_party/signalsmith/LICENSE-linear.txt|signalsmith-linear-LICENSE.txt")
  string(REPLACE "|" ";" parts "${pair}")
  list(GET parts 0 from)
  list(GET parts 1 to)
  configure_file(${CMAKE_SOURCE_DIR}/${from} ${APOTHECA_LICENCE_DIR}/${to} COPYONLY)
  list(APPEND APOTHECA_LICENCES ${APOTHECA_LICENCE_DIR}/${to})
endforeach()
configure_file(${sdl2_SOURCE_DIR}/LICENSE.txt ${APOTHECA_LICENCE_DIR}/sdl2-LICENSE.txt COPYONLY)
list(APPEND APOTHECA_LICENCES ${APOTHECA_LICENCE_DIR}/sdl2-LICENSE.txt)
target_sources(Apotheca PRIVATE ${APOTHECA_CHORD_PACKS} ${APOTHECA_LICENCES})
set_source_files_properties(${APOTHECA_CHORD_PACKS} PROPERTIES MACOSX_PACKAGE_LOCATION chords)
set_source_files_properties(${APOTHECA_LICENCES} PROPERTIES MACOSX_PACKAGE_LOCATION licences)

# The owner's knob art for the dials (assets/knobs/, made by scripts/make-knob-art.py on the desk: the build cannot run
# it), in the bundle's knobs/ folder, where knob_art.cpp looks first.
file(GLOB APOTHECA_KNOB_ART CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/assets/knobs/*.png)
target_sources(Apotheca PRIVATE ${APOTHECA_KNOB_ART})
set_source_files_properties(${APOTHECA_KNOB_ART} PROPERTIES MACOSX_PACKAGE_LOCATION knobs)
# The faceplate's grain (assets/faceplate/, made by scripts/make-faceplate-art.py on the desk), in the bundle's
# faceplate/ folder, where faceplate.cpp looks first (through knob_art.cpp's reader).
file(GLOB APOTHECA_FACEPLATE_ART CONFIGURE_DEPENDS ${CMAKE_SOURCE_DIR}/assets/faceplate/*.png)
target_sources(Apotheca PRIVATE ${APOTHECA_FACEPLATE_ART})
set_source_files_properties(${APOTHECA_FACEPLATE_ART} PROPERTIES MACOSX_PACKAGE_LOCATION faceplate)
set_source_files_properties(${CMAKE_SOURCE_DIR}/app/knob_art.cpp PROPERTIES COMPILE_OPTIONS
  "-Wno-unused-function;-Wno-sign-compare;-Wno-unused-but-set-variable;-Wno-implicit-fallthrough")
# Kept as they are: Xcode's own PNG squeeze writes Apple's CgBI form (stb_image reads it too, but not as made).
set_target_properties(Apotheca PROPERTIES XCODE_ATTRIBUTE_COMPRESS_PNG_FILES "NO" XCODE_ATTRIBUTE_STRIP_PNG_TEXT "NO")
