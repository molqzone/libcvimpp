crate(
    NAME cvi_frame
    TYPE ${CVIMPP_CRATE_TYPE}
    DEPS cvi_sys
    PRIVATE_DEPS cvi::mpi
)
