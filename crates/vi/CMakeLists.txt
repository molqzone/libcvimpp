crate(
    NAME cvi_vi
    TYPE SHARED
    DEPS cvi_sys cvi_frame
    PRIVATE_DEPS cvi::mpi
)
