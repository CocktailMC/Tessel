#pragma once
#if __has_include(<systemd/sd-bus.h>)
#include <systemd/sd-bus.h>
#else
// Runtime-only Linux installations can link the same public libsystemd C ABI.
// Keep all bus objects opaque, including the optional error and slot arguments.
extern "C" {
struct sd_bus;
struct sd_bus_message;
struct sd_bus_slot;
struct sd_bus_error;
int sd_bus_open_user(sd_bus**);
int sd_bus_new(sd_bus**);
int sd_bus_set_address(sd_bus*,const char*);
int sd_bus_set_bus_client(sd_bus*,int);
int sd_bus_start(sd_bus*);
int sd_bus_get_unique_name(sd_bus*,const char**);
sd_bus* sd_bus_flush_close_unref(sd_bus*);
int sd_bus_process(sd_bus*,sd_bus_message**);
int sd_bus_add_filter(sd_bus*,sd_bus_slot**,int(*)(sd_bus_message*,void*,sd_bus_error*),void*);
int sd_bus_call_method(sd_bus*,const char*,const char*,const char*,const char*,sd_bus_error*,sd_bus_message**,const char*,...);
int sd_bus_message_get_type(sd_bus_message*,unsigned char*);
const char* sd_bus_message_get_member(sd_bus_message*);
const char* sd_bus_message_get_interface(sd_bus_message*);
const char* sd_bus_message_get_path(sd_bus_message*);
int sd_bus_message_read(sd_bus_message*,const char*,...);
int sd_bus_message_append(sd_bus_message*,const char*,...);
int sd_bus_message_open_container(sd_bus_message*,char,const char*);
int sd_bus_message_close_container(sd_bus_message*);
int sd_bus_message_new_method_return(sd_bus_message*,sd_bus_message**);
int sd_bus_send(sd_bus*,sd_bus_message*,std::uint64_t*);
int sd_bus_reply_method_return(sd_bus_message*,const char*,...);
int sd_bus_reply_method_errorf(sd_bus_message*,const char*,const char*,...);
int sd_bus_emit_signal(sd_bus*,const char*,const char*,const char*,const char*,...);
sd_bus_message* sd_bus_message_unref(sd_bus_message*);
}
#endif
