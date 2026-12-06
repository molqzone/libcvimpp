# Crate order follows the dependency chain, not the alphabet: a crate may only
# depend on the ones above it in this list.
add_subdirectory(sys)
add_subdirectory(frame)
add_subdirectory(vpss)
add_subdirectory(venc)
add_subdirectory(camera)
