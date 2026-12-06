crate(
    NAME cvi_camera
    TYPE SHARED
    DEPS cvi_sys cvi_frame cvi_vpss cvi_venc
    PRIVATE_DEPS cvi::mpi
)
