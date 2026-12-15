# Community Kingpin's renderer (ref_gl.dll; ref_gl.so outside Windows) for Kingpin: Life of Crime. A target of the
# repository's top-level CMakeLists.txt (add_subdirectory(ref_gl)), which puts the library beside the engine.

set(REF_GEN_DIR "${CMAKE_CURRENT_BINARY_DIR}/gen")

# the commit the build comes from and whether tracked files differ from it, for gl_crash.c and the version resource
kp_buildid_target(ref_buildid ref "${REF_GEN_DIR}/ref_build.h")

# the window and OpenGL binding, the platform layer, the version resource and the exports (GetRefAPI, GetRefAPIEx,
# GetRefVersion: ref_gl.def on Windows, ref_gl.ver elsewhere). On Windows both window paths: glw_imp.c (Win32 and wgl)
# and glw_sdl.c (SDL3, for a host that offers it); elsewhere SDL3 only, with the OpenGL library loaded through SDL3
# (qgl_sdl.c), and the engine's q_shunix.c beside the renderer's own
if(WIN32)
	set(REF_GL_WINDOW_SOURCES glw_imp.c glw_sdl.c)
	set(REF_GL_PLATFORM_SOURCES q_shwin.c qgl_win.c)
	set(REF_GL_RESOURCE ref_gl.rc ref_gl.def)
else()
	set(REF_GL_WINDOW_SOURCES glw_sdl.c)
	set(REF_GL_PLATFORM_SOURCES q_shunix.c ../unix/q_shunix.c qgl_sdl.c)
endif()

# Android: the renderer is libref_gl.so in the APK (the engine loads it by that name). The GLES 3 fixed-function
# compatibility backend is based on kingpin-recomp's glemu implementation; it is compiled only into the Android
# renderer while the integration is being completed. No version script: the script is a GNU ld feature, and the
# renderer's exports are found by dlsym by name.
if(ANDROID)
	if(NOT GL4ES_INCLUDE_DIR)
		set(GL4ES_INCLUDE_DIR "${CMAKE_CURRENT_SOURCE_DIR}/../android/deps/gl4es/include")
	endif()
	if(NOT EXISTS "${GL4ES_INCLUDE_DIR}/GL/gl.h")
		message(FATAL_ERROR "Android currently needs the legacy GL headers while the GLES 3 backend is integrated: ${GL4ES_INCLUDE_DIR}")
	endif()
	list(APPEND REF_GL_ANDROID_SOURCES gl_emu.cpp gl_emu_bridge.cpp gl_gles3.cpp)
endif()

# In link order.
set(REF_GL_SOURCES
	gl_draw.c gl_image.c gl_light.c gl_mesh.c gl_model.c
	gl_rmain.c gl_rmisc.c gl_rsurf.c gl_warp.c
	${REF_GL_WINDOW_SOURCES}
	q_shared.c
	${REF_GL_PLATFORM_SOURCES}
	gl_envmap.c gl_sprfx.c gl_part.c gl_mlight.c gl_refl.c gl_lpaint.c
	gl_prof.c gl_fx.c gl_glstate.c gl_fxtest.c gl_mdigest.c gl_imgdec.c
	gl_imgenc.c gl_rmload.c gl_rmhd.c gl_rmgltf.c gl_rmgltfcheck.c gl_rmgltfmat.c gl_rmgltfmorph.c gl_rmgltfskin.c gl_rmmd3.c gl_rmskel.c gl_rmanim.c gl_rmprops.c
	gl_cgltf.c gl_rmdraw.c gl_rmgpu.c gl_rworld.c gl_rovl.c gl_rdrip.c
	gl_post.c gl_rmtest.c gl_caps.c gl_buffer.c gl_program.c gl_vstate.c gl_overlay.c gl_scale.c
	gl_selftest.c mikktspace.c gl_logstats.c gl_clarity.c gl_crash.c
	${REF_GL_RESOURCE}
	# the engine's SHA-256 (qcommon/sha256.c), for gl_rovl.c's check of the map the overlay was made for
	../qcommon/sha256.c
	${REF_GL_ANDROID_SOURCES}
	)

add_library(ref_gl SHARED ${REF_GL_SOURCES})
add_dependencies(ref_gl ref_buildid)
target_include_directories(ref_gl PRIVATE "$<$<COMPILE_LANGUAGE:RC>:${CMAKE_CURRENT_SOURCE_DIR}>" "${REF_GEN_DIR}")
if(WIN32)
	target_link_libraries(ref_gl PRIVATE kernel32 user32 gdi32 winmm)
	# SDL3.dll is delay-loaded: ref_gl.dll loads without it (the original kingpin.exe has none), and glw_sdl.c calls it
	# only after finding the host's copy in the process
	target_link_libraries(ref_gl PRIVATE SDL3::SDL3 delayimp)
	target_link_options(ref_gl PRIVATE "/DELAYLOAD:SDL3.dll")
elseif(ANDROID)
	# no OpenGL at link time: qgl_sdl.c takes the entry points from GL4ES' libGL.so with dlsym
	target_include_directories(ref_gl PRIVATE "${GL4ES_INCLUDE_DIR}")
	find_package(Threads REQUIRED)
	target_link_libraries(ref_gl PRIVATE SDL3::SDL3 GLESv3 m Threads::Threads log)
	if(NOT "${CMAKE_C_FLAGS} ${CMAKE_SHARED_LINKER_FLAGS}" MATCHES "-fsanitize")
		target_link_options(ref_gl PRIVATE LINKER:--no-undefined)
	endif()
else()
	# ref_gl.so exports what ref_gl.ver lists and takes nothing from the executable: every symbol is resolved at link
	# time, except under the sanitizers, whose run time the executable carries. OpenGL is not linked: qgl_sdl.c has SDL3
	# load it. SDL3 is found beside the library first (the run path $ORIGIN): the library is beside the engine, where the
	# build copies libSDL3.so.0 for both, and the engine has already loaded it when it loads the renderer. The threads
	# library is for unix/q_shunix.c's lock.
	find_package(OpenGL)
	if(NOT OPENGL_INCLUDE_DIR)
		message(FATAL_ERROR "OpenGL headers (GL/gl.h) not found. Outside Windows the renderer needs the OpenGL development "
			"files. Debian and Ubuntu: apt install libgl-dev.")
	endif()
	target_include_directories(ref_gl PRIVATE "${OPENGL_INCLUDE_DIR}")
	find_package(Threads REQUIRED)
	target_link_libraries(ref_gl PRIVATE SDL3::SDL3 m Threads::Threads)
	target_link_options(ref_gl PRIVATE "LINKER:--version-script=${CMAKE_CURRENT_SOURCE_DIR}/ref_gl.ver")
	if(NOT "${CMAKE_C_FLAGS} ${CMAKE_SHARED_LINKER_FLAGS}" MATCHES "-fsanitize")
		target_link_options(ref_gl PRIVATE LINKER:--no-undefined)
	endif()
	set_target_properties(ref_gl PROPERTIES
		LINK_DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/ref_gl.ver"
		BUILD_RPATH "$ORIGIN"
		INSTALL_RPATH "$ORIGIN")
endif()
# ref_gl.dll / ref_gl.so (no "lib" prefix), and no ref_gl_EXPORTS define: ref_gl.def or ref_gl.ver names the exports.
# Android is the exception: an APK's libraries are only installed when their name starts with lib, so there the
# renderer is libref_gl.so (and sdl/vid_sdl.c asks for that name there).
if(ANDROID)
	set_target_properties(ref_gl PROPERTIES
		PREFIX "lib"
		DEFINE_SYMBOL "")
else()
	set_target_properties(ref_gl PROPERTIES
		PREFIX ""
		DEFINE_SYMBOL "")
endif()
if(NOT MSVC)
	# mikktspace.c is third-party code, kept as published (MSVC is silent at /W3): Clang flags two counters in it that are
	# set and never read
	set_source_files_properties(mikktspace.c PROPERTIES COMPILE_OPTIONS "-Wno-unused-but-set-variable")
endif()
