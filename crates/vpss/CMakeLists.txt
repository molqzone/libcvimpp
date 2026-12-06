crate(
    NAME cvi_vpss
    TYPE SHARED
    DEPS cvi_sys cvi_frame
    PRIVATE_DEPS cvi::mpi
)
