crate(
    NAME cvi_vi
    TYPE ${CVIMPP_CRATE_TYPE}
    DEPS cvi_sys cvi_frame
    PRIVATE_DEPS cvi::mpi
)
