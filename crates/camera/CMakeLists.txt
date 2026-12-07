crate(
    NAME cvi_camera
    TYPE ${CVIMPP_CRATE_TYPE}
    DEPS cvi_sys cvi_frame cvi_vi cvi_vpss cvi_venc
    PRIVATE_DEPS cvi::mpi
)
