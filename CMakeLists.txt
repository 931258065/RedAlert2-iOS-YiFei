# =============================================================================
# Red Alert 2 / Yuri's Revenge - Native iPadOS / iOS arm64 static recompilation
# =============================================================================
cmake_minimum_required(VERSION 3.20)

# RA2_TARGET: "game" (Red Alert 2) or "gamemd" (Yuri's Revenge)
set(RA2_TARGET "game" CACHE STRING "Target binary to build: 'game' (Red Alert 2) or 'gamemd' (Yuri's Revenge)")
set(BUNDLE_ID_PREFIX "com.ra2port" CACHE STRING "Prefix for Bundle Identifier")
set(DEVELOPMENT_TEAM "" CACHE STRING "Apple Developer Team ID")
set(CODE_SIGN_STYLE "Automatic" CACHE STRING "Code signing style (Automatic / Manual)")

if(RA2_TARGET STREQUAL "game")
  project(RedAlert2 C OBJC)
  set(TARGET_NAME RedAlert2)
  set(APP_NAME "Red Alert 2")
  set(APP_EXE "game.exe")
  set(APP_ICON_NAME "AppIcon")
  set(BUNDLE_ID "${BUNDLE_ID_PREFIX}.redalert2")
  set(GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/recomp/gen_game")
  set(INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Info-ra2.plist")
  set(TARGET_ASSETS
    "ra2.mix"
    "language.mix"
    "maps01.mix"
    "maps02.mix"
    "movies01.mix"
    "movies02.mix"
    "multi.mix"
    "theme.mix"
    "game.exe"
    "RA2.INI"
    "Blowfish.dll"
    "BINKW32.DLL"
  )
else()
  project(YurisRevenge C OBJC)
  set(TARGET_NAME YurisRevenge)
  set(APP_NAME "Yuri's Revenge")
  set(APP_EXE "gamemd.exe")
  set(APP_ICON_NAME "AppIcon-YR")
  set(BUNDLE_ID "${BUNDLE_ID_PREFIX}.yurisrevenge")
  set(GEN_DIR "${CMAKE_CURRENT_SOURCE_DIR}/recomp/gen_yr")
  set(INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Info-yr.plist")
  set(TARGET_ASSETS
    "ra2.mix"
    "conquer.mix"
    "language.mix"
    "ra2md.mix"
    "langmd.mix"
    "expandmd01.mix"
    "expandmd94.mix"
    "expandmd96.mix"
    "expandmd97.mix"
    "ares.mix"
    "audiomd.mix"
    "mapsmd03.mix"
    "mapsmd03_ra2.mix"
    "multimd.mix"
    "movmd03.mix"
    "ra2md.csf"
    "game.fnt"
    "cameo.mix"
    "cameomd.mix"
    "cameo.pal"
    "ra2.csf"
    "test1.yrm"
    "2peaks.yrm"
    "4SA.yrm"
    "4SA-Land.yrm"
    "mode_YR.mix"
    "mode_RA2.mix"
    "mode_GH.mix"
    "mode_DDLYGH.mix"
    "mode_TR.mix"
    "mode_ZDYT.mix"
    "mode_MO.mix"
    "mode_TECH40.mix"
    "mode_TECH27.mix"
    "tech40_Expandmd01.mix"
    "tech40_Expandmd02.mix"
    "tech40_Expandmd03.mix"
    "tech40_Expandmd04.mix"
    "tech40_Expandmd96.mix"
    "tech40_Expandmd97.mix"
    "tech40_Expandmd98.mix"
    "tech40_Ecachemd01.mix"
    "tech40_Ecachemd02.mix"
    "tech40_Ecachemd03.mix"
    "tech40_Ecachemd04.mix"
    "tech40_Ecachemd10.mix"
    "tech40_Ecachemd99.mix"
    "tech40_language.mix"
    "tech40_langmd.mix"
    "tech40_ra2md.csf"
    "tech27_Ecache01.mix"
    "tech27_Ecache02.mix"
    "tech27_Ecache03.mix"
    "tech27_Ecache04.mix"
    "tech27_Expand99.mix"
    "tech27_language.mix"
    "tech27_ra2md.csf"
    "yf_base.mix"
    "yf_extra.mix"
    "yf_multimd.mix"
    "yf_langmd.mix"
    "yf_language.mix"
    "yf_ares.mix"
    "yf_ra2md.csf"
    "yf_mapsmd03.mix"
    "mode_ZB49.mix"
    "zb_ra2md.csf"
    "zb_Expandmd01_plain.mix"
    "zb_mapsmd03_plain.mix"
    "zb_Expandmd99_plain.mix"
    "zb_ra2md_plain.mix"
    "zb49_china_flag_43x21.pcx"
    "zb_Expandmd01.mix"
    "zb_Expandmd02.mix"
    "zb_Expandmd03.mix"
    "zb_Expandmd98.mix"
    "zb_Expandmd99.mix"
    "zb_Ecachemd01.mix"
    "zb_Ecachemd02.mix"
    "zb_Ecachemd03.mix"
    "zb_Ecachemd04.mix"
    "zb_Ecachemd05.mix"
    "zb_Ecachemd06.mix"
    "zb_Ecachemd07.mix"
    "zb_multimd.mix"
    "zb_langmd.mix"
    "zb_language.mix"
    "zb_ra2md.mix"
    "zb_mapsmd03.mix"
    "stock_mapsmd03.mix"
    "mo94.mix"
    "mo95.mix"
    "mo96.mix"
    "mo97.mix"
    "mo98.mix"
    "mo99.mix"
    "mo_ra2md.csf"
    "mo_base_ra2md.mix"
    "mo_base_ra2.mix"
    "mo_language.mix"
    "mo_langmd.mix"
    "MPBattleMO.ini"
    "MPCoopMO.ini"
    "MPFreeForAllMO.ini"
    "MPUnholyMO.ini"
    "MISSIONSMD.PKT"
    "yr_playable.pkt"
    "legacy_playable.pkt"
    "mode_main_YR.mix"
    "mode_main_RA2.mix"
    "thememd.mix"
    "gamemd.exe"
    "RA2MD.INI"
    "Blowfish.dll"
    "BINKW32.DLL"
  )
endif()

message(STATUS "Configuring ${APP_NAME} (${TARGET_NAME}) with bundle ID ${BUNDLE_ID}")

# Enable Xcode scheme generation
set(CMAKE_XCODE_GENERATE_SCHEME ON)
set(CMAKE_XCODE_SCHEME_DISABLE_MAIN_THREAD_CHECKER ON)

# iOS Dependencies (Both Device and Simulator are supported from the same project)
set(IOS_DEV_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/deps/installed-ios")
set(IOS_SIM_DEPS "${CMAKE_CURRENT_SOURCE_DIR}/deps/installed-ios-sim")

# Recompiled C sources
file(GLOB GEN_SOURCES CONFIGURE_DEPENDS "${GEN_DIR}/*.c")
if(NOT GEN_SOURCES)
  message(FATAL_ERROR "No generated sources found in ${GEN_DIR}. Run setup.py first.")
endif()

# Win32 HLE runtime sources
file(GLOB HLE_SOURCES CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/src/win32hle/*.c")
list(FILTER HLE_SOURCES EXCLUDE REGEX "_selftest\\.c$")

# Runtime sources
set(RUNTIME_SOURCES
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/main.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/blowfish.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/script.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/mods.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/menu.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/hdvox.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime/queuefive.c"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/ios/ios_display_bridge.m"
  ${HLE_SOURCES}
)

# App bundle target
add_executable(${TARGET_NAME} MACOSX_BUNDLE ${RUNTIME_SOURCES} ${GEN_SOURCES})

# Target properties
set_target_properties(${TARGET_NAME} PROPERTIES
  MACOSX_BUNDLE TRUE
  MACOSX_BUNDLE_INFO_PLIST "${INFO_PLIST}"
  MACOSX_BUNDLE_GUI_IDENTIFIER "${BUNDLE_ID}"
  MACOSX_BUNDLE_BUNDLE_NAME "${APP_NAME}"
  XCODE_ATTRIBUTE_PRODUCT_BUNDLE_IDENTIFIER "${BUNDLE_ID}"
  XCODE_ATTRIBUTE_TARGETED_DEVICE_FAMILY "1,2"
  XCODE_ATTRIBUTE_SUPPORTS_XR_DESIGNED_FOR_IPHONE_IPAD "YES"
  XCODE_ATTRIBUTE_ENABLE_BITCODE "NO"
  XCODE_ATTRIBUTE_ARCHS "arm64"
  XCODE_ATTRIBUTE_ONLY_ACTIVE_ARCH "YES"
  XCODE_ATTRIBUTE_ASSETCATALOG_COMPILER_APPICON_NAME "${APP_ICON_NAME}"
  "XCODE_ATTRIBUTE_LIBRARY_SEARCH_PATHS[sdk=iphoneos*]" "$(inherited) ${IOS_DEV_DEPS}/lib"
  "XCODE_ATTRIBUTE_LIBRARY_SEARCH_PATHS[sdk=iphonesimulator*]" "$(inherited) ${IOS_SIM_DEPS}/lib"
)

set_target_properties(${TARGET_NAME} PROPERTIES
  XCODE_ATTRIBUTE_CODE_SIGN_STYLE "Automatic"
  XCODE_ATTRIBUTE_CODE_SIGNING_ALLOWED "YES"
  XCODE_ATTRIBUTE_CODE_SIGN_IDENTITY "Apple Development"
)
if(DEVELOPMENT_TEAM)
  set_target_properties(${TARGET_NAME} PROPERTIES
    XCODE_ATTRIBUTE_DEVELOPMENT_TEAM "${DEVELOPMENT_TEAM}"
  )
endif()

# Include App Icon Assets
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Assets.xcassets")
  target_sources(${TARGET_NAME} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Assets.xcassets")
  set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/packaging/ios/Assets.xcassets" PROPERTIES
    MACOSX_PACKAGE_LOCATION Resources
  )
endif()

option(YIFEI_EXTERNAL_FILES "Read local game files from Documents/GameFiles instead of bundling data" OFF)
if(NOT YIFEI_EXTERNAL_FILES)
# Asset injection into App Bundle (always resolve exact disk casing)
file(GLOB GAME_FILES_ON_DISK CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/*")

function(add_game_asset target_name asset_name)
  string(TOLOWER "${asset_name}" asset_lower)
  set(found_asset "")
  foreach(cand IN LISTS GAME_FILES_ON_DISK)
    get_filename_component(cand_name "${cand}" NAME)
    string(TOLOWER "${cand_name}" cand_lower)
    if(cand_lower STREQUAL asset_lower)
      set(found_asset "${cand}")
      break()
    endif()
  endforeach()
  if(found_asset AND asset_lower STREQUAL "mode_mo.mix")
    set(mo_tool "${CMAKE_CURRENT_SOURCE_DIR}/tools/mo_sidebar.py")
    set(mo_out "${CMAKE_CURRENT_BINARY_DIR}/mode_MO.mix")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
      "${mo_tool}" "${found_asset}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/zb49_art.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_china_side.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_zb49_display.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/mo_ra2md.csf"
      "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/cameo.pal")
    execute_process(COMMAND python3 "${mo_tool}" "${found_asset}" "${mo_out}"
                    RESULT_VARIABLE mo_result)
    if(NOT mo_result EQUAL 0)
      message(FATAL_ERROR "Could not prepare MO sidebar")
    endif()
    set(found_asset "${mo_out}")
  endif()
  if(found_asset AND asset_lower STREQUAL "mode_zb49.mix")
    set(zb_tool "${CMAKE_CURRENT_SOURCE_DIR}/tools/zb49_art.py")
    set(zb_out "${CMAKE_CURRENT_BINARY_DIR}/mode_ZB49.mix")
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
      "${zb_tool}" "${found_asset}" "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_china_side.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/tools/patch_zb49_display.py"
      "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/zb_ra2md.csf"
      "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/cameo.pal")
    execute_process(COMMAND python3 "${zb_tool}" "${found_asset}" "${zb_out}"
                    RESULT_VARIABLE zb_result)
    if(NOT zb_result EQUAL 0)
      message(FATAL_ERROR "Could not prepare 4.9 sidebar art")
    endif()
    set(found_asset "${zb_out}")
  endif()
  if(found_asset)
    target_sources(${target_name} PRIVATE "${found_asset}")
    set_source_files_properties("${found_asset}" PROPERTIES
      MACOSX_PACKAGE_LOCATION Resources
    )
  else()
    message(WARNING "Asset ${asset_name} not found in ra2-files/")
  endif()
endfunction()

foreach(asset IN LISTS TARGET_ASSETS)
  add_game_asset(${TARGET_NAME} "${asset}")
endforeach()

# Keep the custom catalog separate from wildcard .pkt discovery.
if("yf_langmd.mix" IN_LIST TARGET_ASSETS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/yf_langmd.mix" AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/zb_langmd.mix")
  set(FS_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/tools/fs_catalog.py")
  set(FS_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files")
  set(FS_CATALOG "${CMAKE_CURRENT_BINARY_DIR}/fs_playable.dat")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${FS_TOOL}" "${FS_ROOT}/yf_langmd.mix" "${FS_ROOT}/zb_langmd.mix")
  execute_process(COMMAND python3 "${FS_TOOL}" "${FS_ROOT}" "${FS_CATALOG}"
                  RESULT_VARIABLE FS_RESULT)
  if(NOT FS_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to prepare custom skirmish catalog")
  endif()
  target_sources(${TARGET_NAME} PRIVATE "${FS_CATALOG}")
  set_source_files_properties("${FS_CATALOG}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

# Keep the MO compatibility catalog out of wildcard searches for .pkt files.
if("yr_playable.pkt" IN_LIST TARGET_ASSETS AND EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/yr_playable.pkt")
  set(MO_CATALOG_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/tools/mo_catalog.py")
  set(MO_CATALOG_SOURCE "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/yr_playable.pkt")
  set(MO_CATALOG "${CMAKE_CURRENT_BINARY_DIR}/mo_playable.dat")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${MO_CATALOG_TOOL}" "${MO_CATALOG_SOURCE}")
  execute_process(COMMAND python3 "${MO_CATALOG_TOOL}" "${MO_CATALOG_SOURCE}" "${MO_CATALOG}"
                  RESULT_VARIABLE MO_CATALOG_RESULT)
  if(NOT MO_CATALOG_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to prepare MO skirmish catalog")
  endif()
  target_sources(${TARGET_NAME} PRIVATE "${MO_CATALOG}")
  set_source_files_properties("${MO_CATALOG}" PROPERTIES MACOSX_PACKAGE_LOCATION Resources)
endif()

# Isolate original YR sidebar art from mod-specific cameos.
if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/mode_YR.mix" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/cameo.mix" AND
   EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/cameomd.mix")
  set(YR_ICON_TOOL "${CMAKE_CURRENT_SOURCE_DIR}/tools/build_yr_icons.py")
  set(YR_ICON_DIR "${CMAKE_CURRENT_BINARY_DIR}/YRIcons")
  set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS
    "${YR_ICON_TOOL}" "ra2-files/mode_YR.mix" "ra2-files/cameo.mix" "ra2-files/cameomd.mix")
  execute_process(COMMAND python3 "${YR_ICON_TOOL}" "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files" "${YR_ICON_DIR}"
                  RESULT_VARIABLE YR_ICON_RESULT)
  if(NOT YR_ICON_RESULT EQUAL 0)
    message(FATAL_ERROR "Failed to prepare YR sidebar icons")
  endif()
  file(GLOB YR_ICONS "${YR_ICON_DIR}/*.shp")
  target_sources(${TARGET_NAME} PRIVATE ${YR_ICONS})
  set_source_files_properties(${YR_ICONS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/YRIcons)

endif()

# Keep loose scenarios out of other versions' root map enumeration.
# Cooperative entries are in the YR catalog too. Keep both sets behind
# compatible_map so legacy and custom catalogs retain their own scenarios.
file(GLOB YR_STANDARD_MAPS CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/Maps/Standard/*.map"
    "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/Maps/Cooperative/*.map")
target_sources(${TARGET_NAME} PRIVATE ${YR_STANDARD_MAPS})
set_source_files_properties(${YR_STANDARD_MAPS} PROPERTIES MACOSX_PACKAGE_LOCATION Resources/YRStandard)

# Skirmish map packs (.mmx for RA2, .yro and .mmx for YR)
file(GLOB RA2_MAPS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/*.mmx")
file(GLOB YR_MAPS CONFIGURE_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ra2-files/*.yro")
if(RA2_TARGET STREQUAL "game")
  set(TARGET_MAPS ${RA2_MAPS})
else()
  set(TARGET_MAPS ${RA2_MAPS} ${YR_MAPS})
endif()
foreach(map_file IN LISTS TARGET_MAPS)
  target_sources(${TARGET_NAME} PRIVATE "${map_file}")
  set_source_files_properties("${map_file}" PROPERTIES
    MACOSX_PACKAGE_LOCATION Resources
  )
endforeach()

# Folders (Taunts, RMCache)
set(COMMON_ASSET_DIRS "Taunts" "RMCache")
foreach(dir_name IN LISTS COMMON_ASSET_DIRS)
  string(TOLOWER "${dir_name}" dir_lower)
  set(found_dir "")
  foreach(cand IN LISTS GAME_FILES_ON_DISK)
    if(IS_DIRECTORY "${cand}")
      get_filename_component(cand_name "${cand}" NAME)
      string(TOLOWER "${cand_name}" cand_lower)
      if(cand_lower STREQUAL dir_lower)
        set(found_dir "${cand}")
        break()
      endif()
    endif()
  endforeach()
  if(found_dir)
    target_sources(${TARGET_NAME} PRIVATE "${found_dir}")
    set_source_files_properties("${found_dir}" PROPERTIES
      MACOSX_PACKAGE_LOCATION Resources
    )
    add_custom_command(TARGET ${TARGET_NAME} POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_directory
        "${found_dir}"
        "$<TARGET_FILE_DIR:${TARGET_NAME}>/${dir_name}"
    )
  endif()
endforeach()

endif() # NOT YIFEI_EXTERNAL_FILES

# Include directories
target_include_directories(${TARGET_NAME} PRIVATE
  "${CMAKE_CURRENT_SOURCE_DIR}/src/runtime"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/platform/ios"
  "${CMAKE_CURRENT_SOURCE_DIR}/src/win32hle"
  "${GEN_DIR}"
  "${IOS_DEV_DEPS}/include"
  "${IOS_DEV_DEPS}/include/SDL2"
)

# Compiler definitions
if(RA2_TARGET STREQUAL "game")
  target_compile_definitions(${TARGET_NAME} PRIVATE
    RA2_TARGET_GAME=1
    RECOMP_RETADDR=0u
    RECOMP_LOCAL_REGS
    HLE_WITH_FFMPEG
  )
else()
  target_compile_definitions(${TARGET_NAME} PRIVATE
    RA2_TARGET_GAMEMD=1
    RECOMP_RETADDR=0u
    RECOMP_LOCAL_REGS
    HLE_WITH_FFMPEG
  )
endif()

# Link libraries (conditional search paths link appropriate device/sim slices)
target_link_libraries(${TARGET_NAME} PRIVATE
  SDL2main
  SDL2
  SDL2_ttf
  freetype
  avformat
  avcodec
  swresample
  avutil
  "-framework Foundation"
  "-framework UIKit"
  "-framework Metal"
  "-framework MetalKit"
  "-framework AudioToolbox"
  "-framework AVFoundation"
  "-framework CoreGraphics"
  "-framework QuartzCore"
  "-framework CoreAudio"
  "-framework CoreVideo"
  "-framework CoreBluetooth"
  "-framework CoreMotion"
  "-framework CoreHaptics"
  "-framework GameController"
  "-framework OpenGLES"
  pthread m z bz2 iconv
)

# Compiler options
set(GEN_OPT "-O1" CACHE STRING "Optimization for the generated C code")
set_source_files_properties(${GEN_SOURCES} PROPERTIES COMPILE_OPTIONS "-w;${GEN_OPT};-fno-strict-aliasing;-fwrapv")
set_source_files_properties(${RUNTIME_SOURCES} PROPERTIES COMPILE_OPTIONS "-O3")
set_source_files_properties("${CMAKE_CURRENT_SOURCE_DIR}/src/platform/ios/ios_display_bridge.m" PROPERTIES COMPILE_OPTIONS "-x;objective-c;-O3")
target_compile_options(${TARGET_NAME} PRIVATE -fno-strict-aliasing -fwrapv)
