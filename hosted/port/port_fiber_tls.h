/*
 * port_fiber_tls.h - thread-local variables on the fiber port. Included ahead
 * of every source of an edge build (-include: edge/CMakeLists.txt and
 * lib/upstream/family_mruby_edge.rb).
 *
 * Without threads __thread is one plain global, which every task would share.
 * Here all of them go into one section, which port_fiber.c saves and restores
 * at every switch. The section's name is a C identifier, so that the linker
 * defines __start_fmrb_tls and __stop_fmrb_tls around it.
 */
#pragma once

#define __thread        __attribute__( ( section( "fmrb_tls" ) ) )
#define _Thread_local   __attribute__( ( section( "fmrb_tls" ) ) )
