# The app's icon. The PNGs and the .ico are made from kytylink.svg, and up to 20 pixels from kytylink-tiny.svg.
set(KYTYLINK_ICON_DIR "${CMAKE_CURRENT_LIST_DIR}")

# Windows shows a program's first icon for its file, and SDL takes it for the window and the task bar.
function(kytylink_icon program)
	if (WIN32)
		target_sources(${program} PRIVATE "${KYTYLINK_ICON_DIR}/kytylink.rc")
	endif()
endfunction()

# Linux finds it by its name, where the app is in the system's menu. For that the program is called kytylink, and says so to SDL: SDL_SetAppMetadata(..., "kytylink"). Everywhere else the window
# brings its own (app/window/appWindow.cpp).
if (UNIX AND NOT APPLE)
	include(GNUInstallDirs)
	install(FILES "${KYTYLINK_ICON_DIR}/kytylink.desktop" DESTINATION "${CMAKE_INSTALL_DATADIR}/applications" COMPONENT kytylink)
	install(FILES "${KYTYLINK_ICON_DIR}/kytylink.svg" DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/scalable/apps" COMPONENT kytylink)
	foreach (size 16 24 32 48 64 128 256 512)
		install(FILES "${KYTYLINK_ICON_DIR}/kytylink-${size}.png" DESTINATION "${CMAKE_INSTALL_DATADIR}/icons/hicolor/${size}x${size}/apps" RENAME kytylink.png
			COMPONENT kytylink)
	endforeach()
endif()
