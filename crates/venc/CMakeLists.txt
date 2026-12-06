crate(
    NAME cvi_venc
    TYPE SHARED
    DEPS cvi_sys cvi_frame
    PRIVATE_DEPS cvi::mpi
)
