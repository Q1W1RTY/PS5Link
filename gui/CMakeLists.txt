
set(CMAKE_INCLUDE_CURRENT_DIR ON)
set(CMAKE_AUTOMOC ON)
set(CMAKE_AUTORCC ON)

if(APPLE)
	enable_language(OBJCXX)
endif()

find_package(Qt6 REQUIRED COMPONENTS Core Gui Concurrent Svg Qml Quick Widgets)
if(Qt6_VERSION VERSION_GREATER_EQUAL "6.10.0")
	find_package(Qt6 REQUIRED COMPONENTS GuiPrivate)
endif()

find_package(Qt6 COMPONENTS WebEngineQuick)
find_package(Qt6 COMPONENTS DBus)

if(WIN32)
	add_definitions(-DWIN32_LEAN_AND_MEAN)
endif()

set(SOURCE_FILES
	include/exception.h
	src/main.cpp
	include/discoverymanager.h
	src/discoverymanager.cpp
	include/streamsession.h
	src/streamsession.cpp
	include/sessionlog.h
	src/sessionlog.cpp
	include/settings.h
	src/settings.cpp
	include/host.h
	src/host.cpp
	res/resources.qrc
	include/controllermanager.h
	src/controllermanager.cpp
	include/psnaccountid.h
	src/psnaccountid.cpp
	include/psntoken.h
	src/psntoken.cpp
	include/jsonrequester.h
	src/jsonrequester.cpp
	src/qml/qml.qrc
	include/qmlmainwindow.h
	src/qmlmainwindow.cpp
	include/qmlbackend.h
	src/qmlbackend.cpp
	include/qmlcontroller.h
	src/qmlcontroller.cpp
	include/qmlsettings.h
	src/qmlsettings.cpp
	include/qmlsvgprovider.h
	src/qmlsvgprovider.cpp
	include/systemdinhibit.h
	src/systemdinhibit.cpp
	)
set(RESOURCE_FILES "")
option(PS5LINK_BUILD "Build the isolated PS5Link Windows client" OFF)
set(PS5LINK_VERSION "1.10.10" CACHE STRING "PS5Link client version")

if(APPLE)
	list(APPEND RESOURCE_FILES "chiaking.icns")
elseif(WIN32)
	set(CHIAKI_WINDOWS_ICON "${CMAKE_CURRENT_SOURCE_DIR}/chiaking.ico")
	set(CHIAKI_RC_VERSION_MAJOR "${CHIAKI_VERSION_MAJOR}")
	set(CHIAKI_RC_VERSION_MINOR "${CHIAKI_VERSION_MINOR}")
	set(CHIAKI_RC_VERSION_PATCH "${CHIAKI_VERSION_PATCH}")
	set(CHIAKI_RC_COMMENTS "next-generation of Chiaki")
	set(CHIAKI_RC_COMPANY_NAME "Stret Pea")
	set(CHIAKI_RC_FILE_DESCRIPTION "Open-Source PlayStation Remote Play App")
	set(CHIAKI_RC_INTERNAL_NAME "chiaki-ng")
	set(CHIAKI_RC_COPYRIGHT "AGPLv3 Stret Pea 2022")
	set(CHIAKI_RC_ORIGINAL_FILENAME "chiaki.exe")
	set(CHIAKI_RC_PRODUCT_NAME "chiaki-ng")
	if(PS5LINK_BUILD)
		set(CHIAKI_WINDOWS_ICON "${CMAKE_CURRENT_SOURCE_DIR}/assets/ps5link/PS5Link.ico")
		string(REGEX MATCH "^([0-9]+)\\.([0-9]+)\\.([0-9]+)" _ps5link_ver_match "${PS5LINK_VERSION}")
		if(_ps5link_ver_match)
			set(CHIAKI_RC_VERSION_MAJOR "${CMAKE_MATCH_1}")
			set(CHIAKI_RC_VERSION_MINOR "${CMAKE_MATCH_2}")
			set(CHIAKI_RC_VERSION_PATCH "${CMAKE_MATCH_3}")
		endif()
		set(CHIAKI_RC_COMMENTS "PS5Link Remote Play client for Windows")
		set(CHIAKI_RC_COMPANY_NAME "PS5Link")
		set(CHIAKI_RC_FILE_DESCRIPTION "PS5Link PlayStation Remote Play Client")
		set(CHIAKI_RC_INTERNAL_NAME "PS5Link")
		set(CHIAKI_RC_COPYRIGHT "AGPL-3.0-only-OpenSSL PS5Link / chiaki-ng contributors")
		set(CHIAKI_RC_ORIGINAL_FILENAME "PS5Link.exe")
		set(CHIAKI_RC_PRODUCT_NAME "PS5Link")
	endif()
	configure_file(
		${CMAKE_CURRENT_SOURCE_DIR}/chiaking.rc.in
		${CMAKE_CURRENT_BINARY_DIR}/chiaking.rc
		@ONLY)
	list(APPEND RESOURCE_FILES "${CMAKE_CURRENT_BINARY_DIR}/chiaking.rc")
endif()

if(CHIAKI_ENABLE_STEAMDECK_NATIVE AND LINUX)
	list(APPEND SOURCE_FILES
		include/sdinputcontext.h
		src/sdinputcontext.cpp
	)
endif()

if(APPLE)
	list(APPEND SOURCE_FILES
		include/macMicPermission.h
		src/macMicPermission.m
		include/macWakeSleep.h
		src/macWakeSleep.cpp
	)
elseif(WIN32)
	list(APPEND SOURCE_FILES
		include/windowsWakeSleep.h
		src/windowsWakeSleep.cpp
	)
endif()

add_executable(chiaki WIN32
		${RESOURCE_FILES}
		${SOURCE_FILES}
)
target_include_directories(chiaki PRIVATE include)

if(PS5LINK_BUILD)
    if(NOT WIN32)
        message(FATAL_ERROR "PS5Link requires Windows")
    endif()
    target_compile_definitions(chiaki PRIVATE PS5LINK_BUILD "PS5LINK_VERSION_STR=\"${PS5LINK_VERSION}\"")
    target_sources(chiaki PRIVATE include/dx12replay.h include/ds5bt.h src/ps5link.cpp src/ps5linklocale.cpp src/rtxvsr.cpp src/dx12replay.cpp src/ds5bt.cpp)
    include(FetchContent)
    FetchContent_Declare(ps5link_imgui
        GIT_REPOSITORY https://github.com/ocornut/imgui.git
        GIT_TAG f5befd2d29e66809cd1110a152e375a7f1981f06
    )
    FetchContent_MakeAvailable(ps5link_imgui)
    target_sources(chiaki PRIVATE
        ${ps5link_imgui_SOURCE_DIR}/imgui.cpp
        ${ps5link_imgui_SOURCE_DIR}/imgui_draw.cpp
        ${ps5link_imgui_SOURCE_DIR}/imgui_tables.cpp
        ${ps5link_imgui_SOURCE_DIR}/imgui_widgets.cpp
        ${ps5link_imgui_SOURCE_DIR}/backends/imgui_impl_dx12.cpp
    )
    target_include_directories(chiaki PRIVATE ${ps5link_imgui_SOURCE_DIR} ${Opus_INCLUDE_DIRS})
    target_link_libraries(chiaki crypt32 vulkan-1 d3d12 dxgi d3dcompiler avrt winmm setupapi hid cfgmgr32 bthprops ${Opus_LIBRARIES})
    set_target_properties(chiaki PROPERTIES OUTPUT_NAME PS5Link)
endif()

add_library(placebo-libav-impl src/libav_impl.c)
target_link_libraries(placebo-libav-impl PkgConfig::LIBPLACEBO FFMPEG::avcodec FFMPEG::avutil FFMPEG::avformat)
target_link_libraries(chiaki PkgConfig::LIBPLACEBO placebo-libav-impl)

target_link_libraries(chiaki chiaki-lib)
if(CHIAKI_ENABLE_CLI)
	add_definitions(-DCHIAKI_ENABLE_CLI)
	target_link_libraries(chiaki chiaki-cli-lib)
endif()

target_link_libraries(chiaki Qt::Core Qt::Gui Qt::GuiPrivate Qt::Concurrent Qt::Svg Qt::Qml Qt::Quick Qt::Widgets)
if (${Qt6DBus_FOUND} AND NOT WIN32)
	target_link_libraries(chiaki Qt::DBus)
if (NOT APPLE)
	target_compile_definitions(chiaki PRIVATE CHIAKI_HAVE_DBUS)
endif()
endif()
if (${Qt6WebEngineQuick_FOUND})
	target_link_libraries(chiaki Qt::WebEngineQuick)
	target_compile_definitions(chiaki PRIVATE CHIAKI_HAVE_WEBENGINE)
endif()
target_link_libraries(chiaki SDL2::SDL2)
if(CHIAKI_ENABLE_SPEEX)
  target_link_libraries(chiaki PkgConfig::SpeexDSP)
  target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SPEEX)
endif()
if(CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SDL_GAMECONTROLLER)
endif()
if(CHIAKI_ENABLE_SETSU)
	target_link_libraries(chiaki setsu)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_SETSU)
endif()
if(CHIAKI_ENABLE_STEAMDECK_NATIVE)
	target_link_libraries(chiaki sdeck)
	target_compile_definitions(chiaki PRIVATE QT_STATICPLUGIN CHIAKI_GUI_ENABLE_STEAMDECK_NATIVE)
endif()
if(CHIAKI_ENABLE_STEAM_SHORTCUT)
	target_link_libraries(chiaki cpp-steam-tools)
	target_compile_definitions(chiaki PRIVATE CHIAKI_GUI_ENABLE_STEAM_SHORTCUT)
endif()
if(NOT CHIAKI_ENABLE_FFMPEG_DECODER)
	message(FATAL_ERROR "Chiaki GUI requires CHIAKI_ENABLE_FFMPEG_DECODER=ON")
endif()
if(APPLE)
	target_link_libraries(chiaki "-framework AVFoundation" "-framework IOKit")
endif()

# set(CMAKE_CXX_FLAGS "${CMAKE_CXX_FLAGS} -fanalyzer")
set_target_properties(chiaki PROPERTIES
		MACOSX_BUNDLE TRUE
		MACOSX_BUNDLE_INFO_PLIST "${CMAKE_CURRENT_SOURCE_DIR}/MacOSXBundleInfo.plist.in"
		MACOSX_BUNDLE_BUNDLE_NAME chiaki-ng
		MACOSX_BUNDLE_BUNDLE_VERSION ${CHIAKI_VERSION}
		MACOSX_BUNDLE_COPYRIGHT "thestr4ng3r (AGPLv3)"
		MACOSX_BUNDLE_GUI_IDENTIFIER "org.streetpea.chiaking"
		MACOSX_BUNDLE_ICON_FILE chiaking.icns
		RESOURCE "${RESOURCE_FILES}")

install(TARGETS chiaki
		RUNTIME DESTINATION bin
		BUNDLE DESTINATION bin)
install(FILES chiaking.desktop DESTINATION share/applications)
install(FILES chiaking.png DESTINATION share/icons/hicolor/512x512/apps)
install(FILES io.github.streetpea.Chiaki4deck.appdata.xml DESTINATION share/metainfo)
