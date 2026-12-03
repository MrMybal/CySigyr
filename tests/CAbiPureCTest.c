/* CySigyr - CAbiPureCTest.c
 * Pure C11 translation unit testing cysigyr_c.h without any C++ compiler extensions.
 *
 * Copyright (c) 2026 MrMybal CyberAlien - MIT License
 */

#include "cysigyr/c_api/cysigyr_c.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

typedef struct c_signal_capture_t {
    int count;
    float last_delta;
    float last_hp;
} c_signal_capture_t;

static void on_c_damage_signal(void* user_data, const cysigyr_variant_t* args, size_t arg_count) {
    c_signal_capture_t* cap = (c_signal_capture_t*)user_data;
    cap->count += 1;
    if (arg_count >= 2 && args[0].kind == CYSIGYR_VARIANT_F32 && args[1].kind == CYSIGYR_VARIANT_F32) {
        cap->last_delta = args[0].value.f32;
        cap->last_hp = args[1].value.f32;
    }
}

int cysigyr_run_pure_c11_cabi_tests(void) {
    const char* ver = cysigyr_version_string();
    if (ver == NULL || strcmp(ver, "0.1.0") != 0) {
        fprintf(stderr, "C11 test FAIL: version mismatch\n");
        return 1;
    }

    cysigyr_registry_t* reg = cysigyr_global_registry();
    if (reg == NULL) {
        fprintf(stderr, "C11 test FAIL: null global registry\n");
        return 2;
    }

    const cysigyr_type_id_t health_id = cysigyr_type_id_from_name("cabi.Health");
    const cysigyr_type_t* health_type = cysigyr_registry_find_type(reg, health_id);
    if (health_type == NULL || health_type != cysigyr_registry_find_type_by_name(reg, "cabi.Health")) {
        fprintf(stderr, "C11 test FAIL: cabi.Health not found\n");
        return 3;
    }

    if (strcmp(cysigyr_type_name(health_type), "cabi.Health") != 0 || cysigyr_type_field_count(health_type) < 2) {
        fprintf(stderr, "C11 test FAIL: cabi.Health metadata invalid\n");
        return 4;
    }

    /* Enum lookup from pure C */
    const cysigyr_enum_t* mode_enum = cysigyr_registry_find_enum_by_name(reg, "cabi.Mode");
    if (mode_enum == NULL) {
        fprintf(stderr, "C11 test FAIL: cabi.Mode enum not found\n");
        return 5;
    }
    int64_t parsed_mode = -1;
    if (cysigyr_enum_from_string(mode_enum, "Active", &parsed_mode) != CYSIGYR_OK || parsed_mode != 1) {
        fprintf(stderr, "C11 test FAIL: enum_from_string failed\n");
        return 6;
    }
    const char* mode_name = cysigyr_enum_to_string(mode_enum, 1);
    if (mode_name == NULL || strcmp(mode_name, "Active") != 0) {
        fprintf(stderr, "C11 test FAIL: enum_to_string failed\n");
        return 7;
    }

    /* Factory create -> get_field -> set_field -> invoke_method -> signals -> destroy */
    void* inst = cysigyr_type_create_instance(health_type);
    if (inst == NULL) {
        fprintf(stderr, "C11 test FAIL: create_instance failed\n");
        return 8;
    }

    cysigyr_variant_t hp_val;
    memset(&hp_val, 0, sizeof(hp_val));
    if (cysigyr_get_field(reg, health_id, inst, "hp", &hp_val) != CYSIGYR_OK ||
        hp_val.kind != CYSIGYR_VARIANT_F32 || fabsf(hp_val.value.f32 - 100.0f) > 1e-4f) {
        fprintf(stderr, "C11 test FAIL: initial hp get_field failed\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 9;
    }

    /* Read owned string field from C */
    cysigyr_variant_t tag_val;
    memset(&tag_val, 0, sizeof(tag_val));
    if (cysigyr_get_field(reg, health_id, inst, "tag", &tag_val) != CYSIGYR_OK ||
        tag_val.kind != CYSIGYR_VARIANT_STRING || tag_val.value.str.data == NULL ||
        strcmp(tag_val.value.str.data, "player_health_component_long_tag_string") != 0) {
        fprintf(stderr, "C11 test FAIL: owned string get_field failed\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 10;
    }

    /* Set field */
    cysigyr_variant_t new_hp;
    memset(&new_hp, 0, sizeof(new_hp));
    new_hp.kind = CYSIGYR_VARIANT_F32;
    new_hp.value.f32 = 80.0f;
    if (cysigyr_set_field(reg, health_id, inst, "hp", &new_hp) != CYSIGYR_OK) {
        fprintf(stderr, "C11 test FAIL: set_field failed\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 11;
    }

    /* Connect signal from pure C */
    c_signal_capture_t cap;
    memset(&cap, 0, sizeof(cap));
    cysigyr_connection_id_t conn_id = 0;
    if (cysigyr_connect_signal(reg, health_id, inst, "onDamaged", &on_c_damage_signal, &cap, 0, &conn_id) !=
            CYSIGYR_OK ||
        conn_id == 0) {
        fprintf(stderr, "C11 test FAIL: connect_signal failed\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 12;
    }

    /* Invoke method takeDamage(15.0f) -> should update hp to 65.0f and fire C signal callback! */
    cysigyr_variant_t dmg_arg;
    memset(&dmg_arg, 0, sizeof(dmg_arg));
    dmg_arg.kind = CYSIGYR_VARIANT_F32;
    dmg_arg.value.f32 = 15.0f;

    cysigyr_variant_t invoke_ret;
    memset(&invoke_ret, 0, sizeof(invoke_ret));
    if (cysigyr_invoke_method(reg, health_id, inst, "takeDamage", &dmg_arg, 1, &invoke_ret) != CYSIGYR_OK ||
        invoke_ret.kind != CYSIGYR_VARIANT_F32 || fabsf(invoke_ret.value.f32 - 65.0f) > 1e-4f) {
        fprintf(stderr, "C11 test FAIL: invoke_method failed\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 13;
    }

    if (cap.count != 1 || fabsf(cap.last_delta - 15.0f) > 1e-4f || fabsf(cap.last_hp - 65.0f) > 1e-4f) {
        fprintf(stderr, "C11 test FAIL: signal callback not fired correctly\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 14;
    }

    if (cysigyr_disconnect_signal(reg, health_id, inst, "onDamaged", conn_id) != CYSIGYR_OK) {
        fprintf(stderr, "C11 test FAIL: disconnect_signal failed\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 15;
    }

    /* Static method invoke */
    cysigyr_variant_t add_args[2];
    memset(add_args, 0, sizeof(add_args));
    add_args[0].kind = CYSIGYR_VARIANT_I64;
    add_args[0].value.i64 = 19;
    add_args[1].kind = CYSIGYR_VARIANT_I64;
    add_args[1].value.i64 = 23;
    cysigyr_variant_t sum_ret;
    memset(&sum_ret, 0, sizeof(sum_ret));
    if (cysigyr_invoke_static(reg, health_id, "addNumbers", add_args, 2, &sum_ret) != CYSIGYR_OK ||
        sum_ret.kind != CYSIGYR_VARIANT_I64 || sum_ret.value.i64 != 42) {
        fprintf(stderr, "C11 test FAIL: invoke_static failed\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 16;
    }

    /* Export schema JSON via 2-step buffer query */
    size_t required = 0;
    if (cysigyr_export_schema_json(reg, NULL, 0, &required) != CYSIGYR_ERR_BUFFER_TOO_SMALL || required < 32) {
        fprintf(stderr, "C11 test FAIL: schema size query failed\n");
        cysigyr_type_destroy_instance(health_type, inst);
        return 17;
    }
    char* json_buf = (char*)malloc(required);
    if (json_buf == NULL) {
        cysigyr_type_destroy_instance(health_type, inst);
        return 18;
    }
    if (cysigyr_export_schema_json(reg, json_buf, required, &required) != CYSIGYR_OK ||
        strstr(json_buf, "\"cabi.Health\"") == NULL) {
        fprintf(stderr, "C11 test FAIL: schema export failed\n");
        free(json_buf);
        cysigyr_type_destroy_instance(health_type, inst);
        return 19;
    }
    free(json_buf);
    cysigyr_type_destroy_instance(health_type, inst);
    return 0;
}
