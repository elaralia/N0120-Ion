#pragma once

/* Plain-preprocessor copy of SVC_NUMBER_OF_CALLS for svcall_handler_as.S
 * (shared/drivers/svcall.h contains C++ and cannot be assembled).
 * svcall_table.cpp static_asserts that both values match. */
#define PORT_SVC_NUMBER_OF_CALLS 60
