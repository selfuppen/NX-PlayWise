.DEFAULT_GOAL := all
HOST_CC ?= gcc
HOST_CXX ?= g++
HOST_CFLAGS ?= -std=c99 -Wall -Wextra -Werror -Wformat -Wformat-security -I.
include common/version.mk
HOST_BUILD_DIR := build/host
HOST_TEST := $(HOST_BUILD_DIR)/test_host_core
HOST_UI_TEST := $(HOST_BUILD_DIR)/test_ui_state
HOST_RENDER_GATE_TEST := $(HOST_BUILD_DIR)/test_render_gate
HOST_LAB_TEST := $(HOST_BUILD_DIR)/test_device_lab
HOST_SETUP_TEST := $(HOST_BUILD_DIR)/test_nro_setup
HOST_OVERLAY_MEMORY_TEST := $(HOST_BUILD_DIR)/test_overlay_memory
HOST_PCTL_ADAPTER_TEST := $(HOST_BUILD_DIR)/test_pctl_adapter
HOST_USAGE_EVIDENCE_TEST := $(HOST_BUILD_DIR)/test_usage_evidence
HOST_FS_APPEND_TEST := $(HOST_BUILD_DIR)/test_fs_append_retry
HOST_HOT_RELOAD_TEST := $(HOST_BUILD_DIR)/test_hot_reload
HOST_UI_STATUS_TRACE_TEST := $(HOST_BUILD_DIR)/test_ui_status_trace
HOST_INPUT_OWNER_TEST := $(HOST_BUILD_DIR)/test_input_owner
HOST_AUTH_CLOCK_TEST := $(HOST_BUILD_DIR)/test_auth_clock
HOST_NET_COMPANION_TEST := $(HOST_BUILD_DIR)/test_net_companion
HOST_NET_COMPANION_SERVER := $(HOST_BUILD_DIR)/net_companion_host_server
HOST_NET_FUZZ_TEST := $(HOST_BUILD_DIR)/test_net_fuzz
HOST_NET_SWITCH_MAIN_TEST := $(HOST_BUILD_DIR)/test_net_switch_main
HOST_REMOTE_AUTH_TEST := $(HOST_BUILD_DIR)/test_remote_auth
HOST_LAN_REMOTE_TEST := $(HOST_BUILD_DIR)/test_lan_remote
NET_SANITIZE_FLAGS := -fsanitize=address,undefined -fno-omit-frame-pointer
NET_SANITIZE_ENV := ASAN_OPTIONS=detect_leaks=0:abort_on_error=1 UBSAN_OPTIONS=print_stacktrace=1:halt_on_error=1
NET_SANITIZED_TESTS := $(addsuffix _asan,$(HOST_REMOTE_AUTH_TEST) $(HOST_LAN_REMOTE_TEST) $(HOST_NET_COMPANION_TEST) $(HOST_NET_FUZZ_TEST) $(HOST_NET_SWITCH_MAIN_TEST))
NET_SANITIZED_TARGETS := $(NET_SANITIZED_TESTS) $(HOST_NET_COMPANION_SERVER)_asan $(HOST_BUILD_DIR)/net_switch_main_asan.o
NET_SWITCH_SCENARIOS := network backoff wall config idle ipc_idle ipc_repair
HOST_TIME_CLIENT_TEST := $(HOST_BUILD_DIR)/test_time_client
HOST_ONLINE_UPDATE_TEST := $(HOST_BUILD_DIR)/test_online_update
HOST_ONLINE_PACKAGE_TEST := $(HOST_BUILD_DIR)/test_online_package
HOST_ONLINE_NETWORK_TEST := $(HOST_BUILD_DIR)/test_online_network
HOST_ENVIRONMENT_TEST := $(HOST_BUILD_DIR)/test_environment

$(HOST_ENVIRONMENT_TEST): tests/environment/test.c tests/environment/switch.h sysmodule/source/environment.c sysmodule/source/environment.h platform/host/mem_storage.c common/protocol/atmosphere_version.c third_party/cjson/cJSON.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -Itests/environment -o $@ $(filter %.c,$^)

.PHONY: test-environment
test-environment: $(HOST_ENVIRONMENT_TEST)
	$(STAGE_TIMER) global test-host -- $(HOST_ENVIRONMENT_TEST)

test-host: test-environment

$(HOST_ONLINE_UPDATE_TEST): tests/c/test_online_update.c tests/online_update/feed_fixture.h common/update/update.c common/crypto/sha256.c companion/update_install.c platform/host/mem_storage.c third_party/cjson/cJSON.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(filter %.c,$^) -lm

$(HOST_ONLINE_PACKAGE_TEST): tests/online_update/package_test.c companion/nro/online_update_package.c platform/update_fs.c companion/update_install.c common/update/update.c common/crypto/sha256.c third_party/cjson/cJSON.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -Itests/online_update -o $@ $(filter %.c,$^) -lm

.PHONY: test-online-package
test-online-package: $(HOST_ONLINE_PACKAGE_TEST)
	$(STAGE_TIMER) global test-host -- python3 tests/online_update/run_package.py $(HOST_ONLINE_PACKAGE_TEST)
test-host: test-online-package

$(HOST_ONLINE_NETWORK_TEST): tests/online_update/network_test.c tests/online_update/feed_fixture.h tests/online_update/curl/curl.h tests/online_update/switch.h companion/nro/online_update.c companion/nro/online_update.h companion/nro/update_ca.h platform/update_fs.c platform/host/mem_storage.c platform/calendar_store.c common/rules/holiday_calendar.c common/rules/holiday_calendar_import.c common/time/ptc_time.c companion/update_install.c companion/hot_reload_guard.c common/update/update.c common/crypto/sha256.c third_party/cjson/cJSON.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -Itests/online_update -o $@ $(filter %.c,$^) -lm
.PHONY: test-online-network
test-online-network: $(HOST_ONLINE_NETWORK_TEST)
	$(STAGE_TIMER) global test-host -- python3 tests/online_update/run_package.py $(HOST_ONLINE_NETWORK_TEST)
test-host: test-online-network
PACKAGE_TIMESTAMP ?= $(shell date +%Y%m%d-%H%M%S)

COMMON_SRCS := \
	common/notification/reason_event.c \
	common/update/update.c \
	common/crypto/sha256.c \
	common/protocol/error_code.c \
	common/protocol/activity_history.c \
	common/protocol/redemption_history.c \
	common/protocol/request_schema.c \
	common/protocol/remote_auth.c \
	common/protocol/result_builder.c \
	common/token/token_v1.c \
	common/token/token_v2.c \
	common/token/passcode.c \
	common/time/ptc_time.c \
	common/usage/daily_summary.c \
	common/usage/usage_timeline.c \
	common/rules/rules.c \
	common/rules/holiday_calendar.c \
	common/rules/holiday_calendar_import.c \
	common/support/support_export.c \
	common/security/credential_policy.c

THIRD_PARTY_SRCS := \
	third_party/cjson/cJSON.c \
	third_party/qrcodegen/qrcodegen.c

PLATFORM_HOST_SRCS := \
	platform/reason_detail.c \
	platform/ultrahand_config.c \
	platform/update_fs.c \
	platform/install_defaults.c \
	platform/calendar_store.c \
	platform/config_backup.c \
	platform/host/mem_storage.c \
	platform/host/pctl_stub.c \
	platform/host/operation_mode_file.c \
	platform/host/fake_time.c \
	platform/switch/fs_storage.c \
	platform/switch/usage_stats_adapter.c \
	platform/switch/play_timer_settings_layout.c

ORCH_SRCS := \
	companion/overlay/brief_notice.c \
	companion/notification_preferences.c \
	companion/notification_test.c \
	companion/input_owner.c \
	companion/notification_text.c \
	sysmodule/reason_notification.c \
	sysmodule/sysmodule_reason.c \
	companion/update_install.c \
    companion/ui_language.c \
	companion/album_restriction.c \
	companion/hot_reload_guard.c \
	sysmodule/sysmodule_storage.c \
	sysmodule/sysmodule_audit.c \
	sysmodule/sysmodule_history.c \
	sysmodule/sysmodule_results.c \
	sysmodule/sysmodule_control.c \
	sysmodule/sysmodule_setup.c \
	sysmodule/sysmodule_requests.c \
	sysmodule/sysmodule_calendar.c \
	sysmodule/sysmodule_config_backup.c \
	sysmodule/sysmodule_request_grants.c \
	sysmodule/sysmodule_request_recovery.c \
	sysmodule/sysmodule_dock.c \
	sysmodule/sysmodule_passcodes.c \
	sysmodule/sysmodule_core.c \
	companion/auth.c \
	companion/auth_clock.c \
	companion/file_protocol.c \
	companion/transport_client.c \
	companion/request_client.c \
	companion/result_summary.c \
	companion/policy_status.c \
	companion/overlay/input_model.c \
	companion/overlay/bridge.c

TEST_SRCS := tests/c/test_host_core.c tests/c/test_control_safety.c companion/nro/eden_timer.c
UI_STATE_SRCS := companion/nro/ui_state.c companion/nro/ui_plan_state.c companion/nro/ui_navigation_state.c companion/nro/ui_status_state.c companion/nro/ui_input_state.c companion/nro/ui_result_state.c companion/nro/ui_layout.c companion/nro/ui_hit_test.c companion/nro/ptc_audio.c companion/nro/ptc_audio_data.c
UI_RENDER_SRCS := companion/nro/ui_graphics.c companion/nro/ui_render_primitives.c companion/nro/ui_render_text.c companion/nro/ui_render_core.c companion/nro/ui_render_components.c companion/nro/ui_render_action_card.c companion/nro/ui_render_child.c companion/nro/ui_render_setup.c companion/nro/ui_render_plan.c companion/nro/ui_render_pages.c companion/nro/ui_render_dialogs.c companion/nro/ui_render_dialog_policy.c companion/nro/ui_render_dialog_input.c companion/nro/ui_render_overlay_account.c companion/nro/ui_render_overlay_plan.c companion/nro/ui_render_overlay_details.c companion/nro/ui_render_overlay_support.c companion/nro/ui_render_overlays.c
UI_TEST_SRCS := $(UI_STATE_SRCS) companion/nro/ui_theme.c companion/ui_language.c companion/file_protocol.c companion/request_client.c companion/result_summary.c companion/policy_status.c platform/calendar_store.c common/crypto/sha256.c common/protocol/activity_history.c common/protocol/redemption_history.c common/protocol/request_schema.c common/protocol/result_builder.c common/protocol/error_code.c common/token/passcode.c common/rules/rules.c common/rules/holiday_calendar.c common/rules/holiday_calendar_import.c common/time/ptc_time.c common/usage/daily_summary.c common/usage/usage_timeline.c third_party/cjson/cJSON.c tests/c/test_ui_state.c
UI_RENDER_SRCS += companion/nro/ui_render_overlay_lan.c companion/nro/ui_render_overlay_passcodes.c
LAN_REMOTE_SRCS := platform/lan_remote.c net_companion/net_config.c common/protocol/remote_auth.c

STAGE_TIMER ?= python3 tools/build/stage_timer.py

.PHONY: all manifest device-lab-manifest eden-test-manifest build-manifests test-host test-python test ui-previews render-nro-previews render-overlay-previews convert-previews companion-nro companion-overlay sysmodule-nsp net-companion-nsp net-companion-package test-net-companion eden-test-nro packages package-playwise package-complete device-lab-sysmodule device-lab-nro device-lab-overlay device-lab-package clean FORCE_HOST_CONFIG test-ui-scenes test-overlay-scenes

all: test

# A single Make invocation shares source/toolchain discovery across its profiles.
MANIFEST_OUTPUTS :=
ifneq ($(filter manifest sysmodule-nsp net-companion-nsp net-companion-package companion-nro companion-overlay package-playwise package-complete packages pctl-capture-package,$(MAKECMDGOALS)),)
MANIFEST_OUTPUTS += --output release build/generated/release-manifest.json build/generated/release_manifest.h
endif
ifneq ($(filter device-lab-manifest device-lab-sysmodule device-lab-nro device-lab-overlay device-lab-package packages,$(MAKECMDGOALS)),)
MANIFEST_OUTPUTS += --output device-lab build/device-lab/generated/release-manifest.json build/device-lab/generated/release_manifest.h
endif
ifneq ($(filter eden-test-manifest eden-test-nro,$(MAKECMDGOALS)),)
MANIFEST_OUTPUTS += --output eden-test build/eden-test/generated/release-manifest.json build/eden-test/generated/release_manifest.h
endif

manifest device-lab-manifest eden-test-manifest: build-manifests

build-manifests:
	$(STAGE_TIMER) global manifest -- python3 tools/build/generate_release_manifest.py $(MANIFEST_OUTPUTS)

$(HOST_BUILD_DIR):
	mkdir -p $(HOST_BUILD_DIR)

FORCE_HOST_CONFIG:

# Conservative header/include dependencies also cover transitive and test .inc
# inputs. The stamp catches changed flags, compiler versions and removed inputs.
host_headers = $(foreach entry,$(wildcard $1*),$(if $(wildcard $(entry)/.),$(call host_headers,$(entry)/),$(filter %.h %.hpp %.inc,$(entry))))
HOST_HEADERS := $(foreach dir,common companion platform sysmodule net_companion device_lab tests third_party,$(call host_headers,$(dir)/))
HOST_CONFIG := $(HOST_BUILD_DIR)/compile-config
$(HOST_CONFIG): FORCE_HOST_CONFIG | $(HOST_BUILD_DIR)
	@printf '%s\n' '$(HOST_CC)' '$(HOST_CXX)' '$(HOST_CFLAGS)' '$(HOST_HEADERS)' "$$($(HOST_CC) --version)" "$$($(HOST_CXX) --version)" > $@.tmp
	@cmp -s $@.tmp $@ || mv $@.tmp $@
	@rm -f $@.tmp

$(HOST_TEST): $(COMMON_SRCS) $(THIRD_PARTY_SRCS) $(PLATFORM_HOST_SRCS) $(ORCH_SRCS) $(TEST_SRCS) tests/c/test_sd_logic_baseline.inc | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(COMMON_SRCS) $(THIRD_PARTY_SRCS) $(PLATFORM_HOST_SRCS) $(ORCH_SRCS) $(TEST_SRCS)

$(HOST_UI_TEST): $(UI_TEST_SRCS) companion/nro/ui_model.h companion/nro/ui_state.h companion/nro/ui_layout.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(UI_TEST_SRCS) -lm

$(HOST_RENDER_GATE_TEST): tests/c/test_render_gate.c companion/nro/render_gate.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $<

$(HOST_LAB_TEST): common/crypto/sha256.c common/protocol/atmosphere_version.c common/protocol/error_code.c common/protocol/request_schema.c common/protocol/result_builder.c common/token/passcode.c common/time/ptc_time.c common/rules/rules.c common/rules/holiday_calendar.c common/rules/holiday_calendar_import.c third_party/cjson/cJSON.c platform/host/mem_storage.c platform/host/pctl_stub.c platform/host/fake_time.c platform/switch/play_timer_settings_layout.c sysmodule/lab_session.c sysmodule/lab_session_report.c sysmodule/lab_selfdrive.c device_lab/boot_flags.c device_lab/handoff_guard.c device_lab/ui_model.c tests/c/test_device_lab.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -DPLAYWISE_DEVICE_LAB -o $@ $(filter %.c,$^)

# Execute the real NRO orchestration with deterministic host libnx/input shims.
SETUP_TEST_SRCS := $(filter-out tests/c/test_ui_state.c,$(UI_TEST_SRCS)) companion/auth.c companion/auth_clock.c companion/album_restriction.c companion/transport_client.c common/support/support_export.c common/security/credential_policy.c platform/host/mem_storage.c companion/nro/nro_runtime.c companion/nro/nro_actions.c companion/nro/nro_preferences.c companion/nro/nro_setup.c companion/nro/nro_support.c companion/nro/nro_security.c companion/nro/nro_requests.c companion/nro/nro_result_poll.c companion/nro/nro_config_backup.c platform/config_backup.c tests/nro_setup/test.c
SETUP_TEST_SRCS += companion/nro/nro_online_update.c platform/ultrahand_config.c platform/reason_detail.c companion/notification_test.c
SETUP_TEST_SRCS += companion/nro/nro_setup_options.c
SETUP_TEST_SRCS += companion/nro/nro_plan_actions.c
SETUP_TEST_SRCS += companion/nro/nro_lan_remote.c $(LAN_REMOTE_SRCS)
SETUP_TEST_SRCS += companion/nro/nro_pairing.c companion/nro/nro_passcodes.c companion/nro/offline_html_data.c common/token/token_v2.c third_party/qrcodegen/qrcodegen.c
$(HOST_SETUP_TEST): $(SETUP_TEST_SRCS) tests/nro_setup/switch.h tests/nro_setup/release_manifest.h Makefile | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -DPLAYWISE_EDEN -Itests/nro_setup -Icompanion/nro -ffunction-sections -fdata-sections -Wl,--gc-sections,--wrap=ptc_audio_play -o $@ $(SETUP_TEST_SRCS) -lm

$(HOST_OVERLAY_MEMORY_TEST): tests/overlay_memory/test.cpp companion/overlay/vendor/libtesla/include/playwise_glyph_cache.hpp companion/overlay/vendor/libtesla/include/playwise_poll_policy.hpp | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CXX) -std=c++17 -Wall -Wextra -Werror -Wformat -Wformat-security -fno-exceptions -fno-rtti -I. -o $@ $<

$(HOST_PCTL_ADAPTER_TEST): tests/c/test_pctl_adapter.c tests/pctl_adapter/switch.h platform/switch/pctl_adapter.c platform/switch/pctl_adapter.h platform/switch/time_client.h platform/pctl.h platform/switch/play_timer_settings_layout.c common/time/ptc_time.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -Itests/pctl_adapter -o $@ tests/c/test_pctl_adapter.c platform/switch/pctl_adapter.c platform/switch/play_timer_settings_layout.c common/time/ptc_time.c

$(HOST_USAGE_EVIDENCE_TEST): tests/c/test_usage_evidence.c sysmodule/usage_evidence.c sysmodule/usage_evidence.h platform/usage_evidence.h third_party/cjson/cJSON.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ tests/c/test_usage_evidence.c sysmodule/usage_evidence.c third_party/cjson/cJSON.c -lm

$(HOST_BUILD_DIR)/fs_storage_retry_test.o: platform/switch/fs_storage.c platform/switch/fs_storage.h tests/fs_storage/switch.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -D__SWITCH__ -Itests/fs_storage -Dfopen=ptc_test_fopen -Dfprintf=ptc_test_fprintf -Dfclose=ptc_test_fclose -c platform/switch/fs_storage.c -o $@

$(HOST_FS_APPEND_TEST): tests/c/test_fs_append_retry.c $(HOST_BUILD_DIR)/fs_storage_retry_test.o | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ tests/c/test_fs_append_retry.c $(HOST_BUILD_DIR)/fs_storage_retry_test.o

$(HOST_BUILD_DIR)/hot_reload_test.o: companion/nro/hot_reload.c companion/nro/hot_reload.h platform/switch/fs_storage.h tests/hot_reload/switch.h tests/hot_reload/release_manifest.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -Itests/hot_reload -Dfopen=ptc_test_fopen -Dfprintf=ptc_test_fprintf -Dfclose=ptc_test_fclose -c companion/nro/hot_reload.c -o $@

$(HOST_HOT_RELOAD_TEST): tests/hot_reload/test.c tests/hot_reload/switch.h tests/hot_reload/release_manifest.h $(HOST_BUILD_DIR)/hot_reload_test.o $(HOST_BUILD_DIR)/fs_storage_retry_test.o companion/hot_reload_guard.c common/crypto/sha256.c companion/ui_language.c third_party/cjson/cJSON.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -Itests/hot_reload -o $@ $(filter %.c,$^) $(filter %.o,$^) -lm

$(HOST_UI_STATUS_TRACE_TEST): companion/ui_status_trace.c common/crypto/sha256.c third_party/cjson/cJSON.c platform/host/mem_storage.c tests/c/test_ui_status_trace.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(filter %.c,$^)

$(HOST_INPUT_OWNER_TEST): companion/input_owner.c third_party/cjson/cJSON.c platform/host/mem_storage.c tests/c/test_input_owner.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(filter %.c,$^)

$(HOST_AUTH_CLOCK_TEST): tests/c/test_auth_clock.c tests/auth_clock/switch.h companion/auth_clock.c companion/auth_clock.h companion/auth.c platform/host/mem_storage.c common/crypto/sha256.c third_party/cjson/cJSON.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -D__SWITCH__ -Itests/auth_clock -o $@ $(filter %.c,$^)

$(HOST_REMOTE_AUTH_TEST) $(HOST_REMOTE_AUTH_TEST)_asan: tests/c/test_remote_auth.c common/protocol/remote_auth.c common/protocol/request_schema.c common/protocol/error_code.c common/token/passcode.c common/crypto/sha256.c common/security/credential_policy.c common/rules/rules.c common/rules/holiday_calendar.c common/rules/holiday_calendar_import.c common/time/ptc_time.c third_party/cjson/cJSON.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(filter %.c,$^) -lm

LAN_REMOTE_TEST_SRCS := $(LAN_REMOTE_SRCS) platform/host/mem_storage.c platform/config_backup.c \
	platform/calendar_store.c common/protocol/request_schema.c common/protocol/error_code.c common/token/passcode.c \
	common/crypto/sha256.c common/security/credential_policy.c common/rules/rules.c \
	common/rules/holiday_calendar.c common/rules/holiday_calendar_import.c common/time/ptc_time.c \
	common/support/support_export.c third_party/cjson/cJSON.c tests/c/test_lan_remote.c
$(HOST_LAN_REMOTE_TEST) $(HOST_LAN_REMOTE_TEST)_asan: $(LAN_REMOTE_TEST_SRCS) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(filter %.c,$^) -lm

.PHONY: test-lan-remote
test-lan-remote: $(HOST_LAN_REMOTE_TEST)
	$(STAGE_TIMER) global test-host -- $(HOST_LAN_REMOTE_TEST)

test-host: test-lan-remote

$(HOST_TIME_CLIENT_TEST): tests/c/test_time_client.c tests/time_client/switch.h platform/switch/time_client.c platform/switch/time_client.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -D__SWITCH__ -Itests/time_client -o $@ $(filter %.c,$^)

test-host: $(HOST_TEST) $(HOST_UI_TEST) $(HOST_LAB_TEST) $(HOST_SETUP_TEST) $(HOST_PCTL_ADAPTER_TEST) $(HOST_USAGE_EVIDENCE_TEST) $(HOST_FS_APPEND_TEST) $(HOST_OVERLAY_MEMORY_TEST) $(HOST_HOT_RELOAD_TEST) $(HOST_UI_STATUS_TRACE_TEST) $(HOST_INPUT_OWNER_TEST) $(HOST_AUTH_CLOCK_TEST) $(HOST_TIME_CLIENT_TEST) $(HOST_ONLINE_UPDATE_TEST) $(HOST_REMOTE_AUTH_TEST)
	$(STAGE_TIMER) global test-host -- sh -c '$(HOST_TEST) && $(HOST_UI_TEST) && $(HOST_LAB_TEST) && $(HOST_SETUP_TEST) && $(HOST_PCTL_ADAPTER_TEST) && $(HOST_USAGE_EVIDENCE_TEST) && $(HOST_FS_APPEND_TEST) && $(HOST_OVERLAY_MEMORY_TEST) && $(HOST_HOT_RELOAD_TEST) && $(HOST_UI_STATUS_TRACE_TEST) && $(HOST_INPUT_OWNER_TEST) && $(HOST_AUTH_CLOCK_TEST) && $(HOST_TIME_CLIENT_TEST) && $(HOST_ONLINE_UPDATE_TEST) && $(HOST_REMOTE_AUTH_TEST)'

UI_PREVIEW_SRCS := $(filter-out tests/c/test_ui_state.c,$(UI_TEST_SRCS)) third_party/qrcodegen/qrcodegen.c common/security/credential_policy.c companion/album_restriction.c tests/ui_preview/preview_font.c tests/ui_preview/render.c
$(HOST_BUILD_DIR)/ui_preview: $(UI_PREVIEW_SRCS) $(UI_RENDER_SRCS) companion/nro/ui_graphics.h companion/nro/ui_render_internal.h $(wildcard tests/ui_preview/*.h) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -D_POSIX_C_SOURCE=200809L -DPTC_UI_PREVIEW_ANIM_CLOCK_MS=1024000 -DPTC_UI_PREVIEW_WALL_TIME=1000 -DPTC_UI_PREVIEW_MINUTE_OF_DAY=496 -DPTC_UI_PREVIEW_VERSION=\"3.1.2\" -Itests/ui_preview -o $@ $(UI_PREVIEW_SRCS) $(UI_RENDER_SRCS) -lm

.PHONY: test-ui-primitives
test-ui-primitives: $(HOST_BUILD_DIR)/ui_preview
	$(STAGE_TIMER) global test-ui -- $(HOST_BUILD_DIR)/ui_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf --check-action-confirmations
	$(STAGE_TIMER) global test-ui -- sh -c '$(HOST_BUILD_DIR)/ui_preview --check-primitives && $(HOST_BUILD_DIR)/ui_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf --check-parent-tabs && $(HOST_BUILD_DIR)/ui_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf --check-bedtime-editors && $(HOST_BUILD_DIR)/ui_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf --check-dock-editor && $(HOST_BUILD_DIR)/ui_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf --check-setup-reference'

test-host: test-ui-primitives

.PHONY: test-ui-scenes
test-ui-scenes: $(HOST_BUILD_DIR)/ui_preview
	$(STAGE_TIMER) global test-ui -- $(HOST_BUILD_DIR)/ui_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf --check-all-scenes

test-host: test-ui-scenes

# UI preview generation with the pinned, redistributable documentation font.
OVERLAY_PREVIEW_C_SRCS := companion/policy_status.c companion/ui_language.c companion/overlay/input_model.c companion/overlay/bridge.c companion/transport_client.c common/time/ptc_time.c common/protocol/error_code.c companion/nro/ui_theme.c
$(HOST_BUILD_DIR)/overlay_preview_core.o: $(OVERLAY_PREVIEW_C_SRCS) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -ffunction-sections -fdata-sections -r -o $@ $(OVERLAY_PREVIEW_C_SRCS)

$(HOST_BUILD_DIR)/overlay_preview: tests/overlay_preview/render.cpp tests/overlay_preview/renderer.hpp companion/overlay/source/render_types.hpp companion/overlay/source/render_methods.hpp companion/overlay/source/render_pages.hpp companion/overlay/layout.h $(HOST_BUILD_DIR)/overlay_preview_core.o
	$(STAGE_TIMER) global test-compile -- $(HOST_CXX) -std=c++17 -Wall -Wextra -Werror -Wformat -Wformat-security -I. -ffunction-sections -fdata-sections -Wl,--gc-sections -o $@ tests/overlay_preview/render.cpp $(HOST_BUILD_DIR)/overlay_preview_core.o -lm

.PHONY: test-overlay-header
test-overlay-header: $(HOST_BUILD_DIR)/overlay_preview
	$(STAGE_TIMER) global test-ui -- $(HOST_BUILD_DIR)/overlay_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf --check-header

test-host: test-overlay-header

.PHONY: test-overlay-scenes
test-overlay-scenes: $(HOST_BUILD_DIR)/overlay_preview
	$(STAGE_TIMER) global test-ui -- $(HOST_BUILD_DIR)/overlay_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf --check-all-scenes

test-host: test-overlay-scenes

$(HOST_BUILD_DIR)/overlay_preview_save_test: tests/overlay_preview/test_save.cpp tests/overlay_preview/renderer.hpp companion/ui_emoji.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CXX) -std=c++17 -Wall -Wextra -Werror -Wformat -Wformat-security -I. -o $@ $< -lm

.PHONY: test-overlay-preview-save
test-overlay-preview-save: $(HOST_BUILD_DIR)/overlay_preview_save_test
	$(STAGE_TIMER) global test-ui -- $(HOST_BUILD_DIR)/overlay_preview_save_test third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf $(HOST_BUILD_DIR)/overlay-preview-save

test-host: test-overlay-preview-save

NOTICE_PREVIEW_SRCS := sysmodule/reason_notification.c common/notification/reason_event.c companion/notification_preferences.c companion/notification_text.c companion/input_owner.c platform/reason_detail.c platform/ultrahand_config.c third_party/cjson/cJSON.c
$(HOST_BUILD_DIR)/notice_preview_core.o: $(NOTICE_PREVIEW_SRCS) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -r -o $@ $(NOTICE_PREVIEW_SRCS)

$(HOST_BUILD_DIR)/notice_preview: tests/notification_layout/test.cpp $(HOST_BUILD_DIR)/notice_preview_core.o | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CXX) -std=c++17 -Wall -Wextra -Werror -I. -o $@ tests/notification_layout/test.cpp $(HOST_BUILD_DIR)/notice_preview_core.o -lm

.PHONY: test-notice-layout
test-notice-layout: $(HOST_BUILD_DIR)/notice_preview
	$(STAGE_TIMER) global test-ui -- $(HOST_BUILD_DIR)/notice_preview third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf $(HOST_BUILD_DIR)/reason-notices.html

test-host: test-notice-layout test-render-gate

.PHONY: test-render-gate
test-render-gate: $(HOST_RENDER_GATE_TEST)
	$(STAGE_TIMER) global test-host -- $(HOST_RENDER_GATE_TEST)

HOST_CACHED_TARGETS := $(HOST_TEST) $(HOST_UI_TEST) $(HOST_LAB_TEST) $(HOST_SETUP_TEST) $(HOST_PCTL_ADAPTER_TEST) $(HOST_USAGE_EVIDENCE_TEST) $(HOST_FS_APPEND_TEST) $(HOST_OVERLAY_MEMORY_TEST) $(HOST_HOT_RELOAD_TEST) $(HOST_UI_STATUS_TRACE_TEST) $(HOST_INPUT_OWNER_TEST) $(HOST_AUTH_CLOCK_TEST) $(HOST_TIME_CLIENT_TEST) $(HOST_ONLINE_UPDATE_TEST) $(HOST_ONLINE_PACKAGE_TEST) $(HOST_ONLINE_NETWORK_TEST) $(HOST_BUILD_DIR)/fs_storage_retry_test.o $(HOST_BUILD_DIR)/hot_reload_test.o $(HOST_BUILD_DIR)/ui_preview $(HOST_BUILD_DIR)/overlay_preview_core.o $(HOST_BUILD_DIR)/overlay_preview $(HOST_BUILD_DIR)/overlay_preview_save_test
HOST_CACHED_TARGETS += $(HOST_BUILD_DIR)/notice_preview_core.o $(HOST_BUILD_DIR)/notice_preview $(HOST_RENDER_GATE_TEST) $(HOST_REMOTE_AUTH_TEST) $(HOST_NET_COMPANION_TEST) $(HOST_NET_COMPANION_SERVER)
HOST_CACHED_TARGETS += $(HOST_NET_FUZZ_TEST) $(HOST_NET_SWITCH_MAIN_TEST) $(HOST_BUILD_DIR)/net_switch_main.o
HOST_CACHED_TARGETS += $(HOST_LAN_REMOTE_TEST) $(NET_SANITIZED_TARGETS)
$(NET_SANITIZED_TARGETS): private override HOST_CFLAGS += $(NET_SANITIZE_FLAGS)
NET_COMPANION_SRCS := $(wildcard net_companion/*.c)
NET_HOST_TEST_SRCS := $(NET_COMPANION_SRCS) common/crypto/sha256.c common/protocol/remote_auth.c \
	common/usage/daily_summary.c \
	common/usage/usage_timeline.c \
	common/protocol/request_schema.c common/protocol/error_code.c common/protocol/activity_history.c common/protocol/redemption_history.c common/token/passcode.c \
	common/security/credential_policy.c common/time/ptc_time.c common/rules/rules.c \
	common/rules/holiday_calendar.c common/rules/holiday_calendar_import.c platform/calendar_store.c third_party/cjson/cJSON.c \
	platform/host/mem_storage.c
NET_SWITCH_SHIM := tests/net_companion/switch_main
$(HOST_NET_COMPANION_TEST) $(HOST_NET_COMPANION_TEST)_asan: $(NET_COMPANION_SRCS) $(COMMON_SRCS) $(THIRD_PARTY_SRCS) $(filter-out platform/switch/fs_storage.c,$(PLATFORM_HOST_SRCS)) $(ORCH_SRCS) tests/c/test_net_companion.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(filter %.c,$^) -lm

test-net-companion: $(HOST_NET_COMPANION_TEST)
	$(STAGE_TIMER) global test-host -- $(HOST_NET_COMPANION_TEST)

$(HOST_NET_COMPANION_SERVER) $(HOST_NET_COMPANION_SERVER)_asan: $(NET_COMPANION_SRCS) $(COMMON_SRCS) $(THIRD_PARTY_SRCS) $(PLATFORM_HOST_SRCS) $(ORCH_SRCS) tests/net_companion/host_server.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -D_POSIX_C_SOURCE=200809L -o $@ $(filter %.c,$^) -lm

.PHONY: test-net-companion-e2e
test-net-companion-e2e: $(HOST_NET_COMPANION_SERVER)
	$(STAGE_TIMER) global test-host -- python3 tests/net_companion/run_e2e.py $(HOST_NET_COMPANION_SERVER)

.PHONY: test-net-fuzz test-net-switch-main
$(HOST_NET_FUZZ_TEST) $(HOST_NET_FUZZ_TEST)_asan: tests/c/test_net_fuzz.c $(NET_HOST_TEST_SRCS) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $(filter %.c,$^) -lm

$(HOST_BUILD_DIR)/net_switch_main.o $(HOST_BUILD_DIR)/net_switch_main_asan.o: net_companion/source/main.c | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -I$(NET_SWITCH_SHIM) \
		-D__SWITCH__ -DPTC_IPC_CLIENT_NET -Dmain=net_companion_switch_main \
		-DPTC_NET_TEST_WRAP_IO -include $(NET_SWITCH_SHIM)/io_shim.h -c $< -o $@

$(HOST_NET_SWITCH_MAIN_TEST): $(HOST_BUILD_DIR)/net_switch_main.o
$(HOST_NET_SWITCH_MAIN_TEST)_asan: $(HOST_BUILD_DIR)/net_switch_main_asan.o
$(HOST_NET_SWITCH_MAIN_TEST) $(HOST_NET_SWITCH_MAIN_TEST)_asan: $(NET_SWITCH_SHIM)/test.c $(NET_HOST_TEST_SRCS) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -I$(NET_SWITCH_SHIM) \
		-D__SWITCH__ -DPTC_IPC_CLIENT_NET -o $@ $(filter %.c %.o,$^) -lm

test-net-fuzz: $(HOST_NET_FUZZ_TEST)
	$(STAGE_TIMER) global test-host -- $(HOST_NET_FUZZ_TEST)

test-net-switch-main: $(HOST_NET_SWITCH_MAIN_TEST)
	set -e; for scenario in $(NET_SWITCH_SCENARIOS); do \
		$(STAGE_TIMER) global test-host -- $(HOST_NET_SWITCH_MAIN_TEST) $$scenario; \
	done

.PHONY: test-net-sanitizers
test-net-sanitizers: $(NET_SANITIZED_TESTS) $(HOST_NET_COMPANION_SERVER)_asan
	$(NET_SANITIZE_ENV) $(STAGE_TIMER) global test-host -- $(HOST_REMOTE_AUTH_TEST)_asan
	$(NET_SANITIZE_ENV) $(STAGE_TIMER) global test-host -- $(HOST_LAN_REMOTE_TEST)_asan
	$(NET_SANITIZE_ENV) $(STAGE_TIMER) global test-host -- $(HOST_NET_COMPANION_TEST)_asan
	$(NET_SANITIZE_ENV) $(STAGE_TIMER) global test-host -- $(HOST_NET_FUZZ_TEST)_asan
	set -e; for scenario in $(NET_SWITCH_SCENARIOS); do \
		$(NET_SANITIZE_ENV) $(STAGE_TIMER) global test-host -- $(HOST_NET_SWITCH_MAIN_TEST)_asan $$scenario; \
	done
	$(NET_SANITIZE_ENV) $(STAGE_TIMER) global test-host -- python3 tests/net_companion/run_e2e.py $(HOST_NET_COMPANION_SERVER)_asan

test-host: test-net-companion test-net-companion-e2e test-net-fuzz test-net-switch-main test-net-sanitizers

$(HOST_CACHED_TARGETS): $(HOST_CONFIG) $(HOST_HEADERS) Makefile
$(HOST_ENVIRONMENT_TEST): $(HOST_CONFIG) $(HOST_HEADERS) Makefile

.PHONY: render-nro-previews render-overlay-previews convert-previews ui-previews
# Documentation snapshots are optional; full visual coverage is explicit.
PREVIEW_SCOPE ?= docs-zh
PREVIEW_JOBS ?= 8
PREVIEW_FORCE ?=
render-nro-previews: $(HOST_BUILD_DIR)/ui_preview
	@if [ ! -f third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf ]; then \
		echo "ERROR: missing pinned preview font" >&2; \
		exit 1; \
	fi
	mkdir -p build/ui-previews
	$(STAGE_TIMER) playwise ui-previews -- python3 tools/build/render_ui_previews.py nro --scope $(PREVIEW_SCOPE) --jobs $(PREVIEW_JOBS) $(PREVIEW_FORCE)

render-overlay-previews: $(HOST_BUILD_DIR)/overlay_preview
	@if [ ! -f third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf ]; then \
		echo "ERROR: missing pinned preview font" >&2; \
		exit 1; \
	fi
	mkdir -p build/ui-previews
	$(STAGE_TIMER) playwise overlay-previews -- python3 tools/build/render_ui_previews.py overlay --scope $(PREVIEW_SCOPE) --jobs $(PREVIEW_JOBS) $(PREVIEW_FORCE)

convert-previews: render-nro-previews render-overlay-previews
	$(STAGE_TIMER) playwise convert-previews -- python3 tools/build/render_ui_previews.py convert --scope $(PREVIEW_SCOPE) --jobs $(PREVIEW_JOBS) $(PREVIEW_FORCE)

ui-previews: convert-previews

test-python:
	$(STAGE_TIMER) global test-python -- python3 tools/test.py --report build/host/python-tests.json --replace-report

test: test-host test-python

companion-nro: manifest
	$(STAGE_TIMER) playwise nro -- $(MAKE) -C companion/nro
	mkdir -p build/switch
	cp companion/nro/pctc.nro build/switch/pctc.nro

companion-overlay: manifest
	$(STAGE_TIMER) playwise overlay -- $(MAKE) -C companion/overlay
	mkdir -p build/switch
	cp companion/overlay/playwise.ovl build/switch/playwise.ovl

# Emulator-only NRO. It embeds the production core with a simulated PCTL adapter
# and its own app root, and is deliberately excluded from every package target.
eden-test-nro: eden-test-manifest
	$(STAGE_TIMER) eden-test nro -- $(MAKE) -C companion/nro TARGET=pctc-eden BUILD=build-eden APP_TITLE="PlayWise Eden Test" APP_AUTHOR="PlayWise internal" MANIFEST_INCLUDE=../../build/eden-test/generated DEFINES=-DPLAYWISE_EDEN EDEN_BUILD=1
	mkdir -p build/eden-test
	rm -f build/eden-test/pctc-eden.nro && cp companion/nro/pctc-eden.nro build/eden-test/pctc-eden.nro

.PHONY: lan-web-bundle
lan-web-bundle:
	python3 tools/build/build_lan_web.py --output build/lan-web/index.html.gz

net-companion-nsp: manifest lan-web-bundle
	$(STAGE_TIMER) playwise net-companion -- $(MAKE) -C net_companion
	mkdir -p build/switch
	cp net_companion/playwise-net.nsp build/switch/net-exefs.nsp
	cp net_companion/playwise-net.elf build/switch/playwise-net.elf
	$(DEVKITA64)/bin/aarch64-none-elf-objcopy -O binary build/switch/playwise-net.elf build/switch/playwise-net.bin

net-companion-package: net-companion-nsp
	$(STAGE_TIMER) playwise net-addon-zip -- python3 tools/build/package_net_addon.py --out build/packages/playwise-net-addon --zip build/packages/playwise-net-addon-$(PLAYWISE_VERSION).zip --manifest build/generated/release-manifest.json --net-exefs build/switch/net-exefs.nsp --lan-web build/lan-web/index.html.gz

sysmodule-nsp: manifest
	$(STAGE_TIMER) playwise sysmodule -- sh -c '$(MAKE) -C sysmodule && mkdir -p build/switch && cp sysmodule/pctc-sysmodule.nsp build/switch/exefs.nsp && $(DEVKITA64)/bin/aarch64-none-elf-objcopy -O binary sysmodule/pctc-sysmodule.elf build/switch/pctc-sysmodule.bin'

package-playwise: sysmodule-nsp companion-nro companion-overlay net-companion-nsp
	$(STAGE_TIMER) playwise package-zip -- python3 tools/build/package_sdmc.py --out build/packages/playwise --zip build/packages/playwise-$(PLAYWISE_VERSION).zip --manifest build/generated/release-manifest.json --sysmodule-exefs build/switch/exefs.nsp --nro build/switch/pctc.nro --overlay build/switch/playwise.ovl --emoji-font third_party/fonts/noto-emoji/NotoEmoji-Regular.ttf --net-exefs build/switch/net-exefs.nsp --lan-web build/lan-web/index.html.gz --boot2

package-complete: package-playwise
	$(STAGE_TIMER) playwise-complete offline-html -- python3 tools/build/build_ptc_standalone.py --check
	$(STAGE_TIMER) playwise-complete package-zip -- python3 tools/build/package_delivery.py --standard-package build/packages/playwise-$(PLAYWISE_VERSION).zip --offline-html tools/ptc_frontend/playwise-offline.html --output build/packages/playwise-complete-$(PLAYWISE_VERSION).zip

packages: package-complete device-lab-package

# Internal test target. Built alongside release packages but omits boot2.flag
# so an operator must opt in on the device.
device-lab-sysmodule: device-lab-manifest
	$(STAGE_TIMER) device-lab sysmodule -- sh -c '$(MAKE) -C sysmodule TARGET=pwtl-sysmodule BUILD=build-device-lab CONFIG_JSON=sysmodule.device-lab.json MANIFEST_INCLUDE=../build/device-lab/generated DEFINES=-DPLAYWISE_DEVICE_LAB && mkdir -p build/device-lab/switch && cp sysmodule/pwtl-sysmodule.nsp build/device-lab/switch/exefs.nsp && $(DEVKITA64)/bin/aarch64-none-elf-objcopy -O binary sysmodule/pwtl-sysmodule.elf build/device-lab/switch/pwtl-sysmodule.bin'

device-lab-nro: device-lab-manifest
	$(STAGE_TIMER) device-lab nro -- $(MAKE) -C device_lab/nro
	mkdir -p build/device-lab/switch
	cp device_lab/nro/playwise-device-lab.nro build/device-lab/switch/playwise-device-lab.nro

device-lab-overlay: device-lab-manifest
	$(STAGE_TIMER) device-lab overlay -- $(MAKE) -C device_lab/overlay
	mkdir -p build/device-lab/switch
	cp device_lab/overlay/playwise-device-lab.ovl build/device-lab/switch/playwise-device-lab.ovl

device-lab-package: device-lab-sysmodule device-lab-nro device-lab-overlay
	$(STAGE_TIMER) device-lab package-zip -- python3 tools/build/package_device_lab.py --out build/packages/playwise-device-lab --zip build/packages/playwise-device-lab-$(PLAYWISE_VERSION).zip --manifest build/device-lab/generated/release-manifest.json --sysmodule-exefs build/device-lab/switch/exefs.nsp --nro build/device-lab/switch/playwise-device-lab.nro --overlay build/device-lab/switch/playwise-device-lab.ovl

clean:
	$(STAGE_TIMER) global clean -- sh -c 'rm -rf build/host build/generated build/switch build/packages build/device-lab build/ui-previews || true && if [ "$(CLEAN_EDEN)" = "1" ]; then rm -rf build/eden-test; fi && $(MAKE) -C companion/nro clean || true && rm -rf companion/nro/build-eden companion/nro/pctc-eden.elf companion/nro/pctc-eden.nro companion/nro/pctc-eden.nacp && $(MAKE) -C companion/overlay clean || true && $(MAKE) -C net_companion clean || true && $(MAKE) -C sysmodule clean || true && $(MAKE) -C sysmodule TARGET=pwtl-sysmodule BUILD=build-device-lab clean || true && $(MAKE) -C device_lab/nro clean || true && $(MAKE) -C device_lab/overlay clean || true'

# Explicit independent capability probe; excluded from release targets.
.PHONY: usage-probe-package test-usage-probe-policy
test-usage-probe-policy: $(HOST_BUILD_DIR)/test_usage_probe_policy
	$<

$(HOST_BUILD_DIR)/test_usage_probe_policy: tests/c/test_usage_probe_policy.c usage_probe/boot_policy.h
	mkdir -p $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $<

usage-probe-package: test-usage-probe-policy
	python3 tools/legacy/package_usage_probe.py prepare
	$(MAKE) -C usage_probe
	python3 tools/legacy/package_usage_probe.py package

.PHONY: pctl-capture-package
pctl-capture-package: manifest
	python3 tools/legacy/package_pctl_capture.py prepare
	python3 tools/legacy/package_pctl_capture.py host-test
	python3 tools/legacy/package_pctl_capture.py build
	python3 tools/legacy/package_pctl_capture.py package

$(HOST_BUILD_DIR)/test_overlay_resources: tests/overlay_memory/resources.c companion/overlay/display_clock.h companion/overlay/hidden_poll.h companion/overlay/ui_text_catalog.inc companion/ui_language.c sysmodule/idle_wait.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -DPTC_IPC_CLIENT_OVERLAY -o $@ tests/overlay_memory/resources.c companion/ui_language.c

test-host: test-overlay-resources
.PHONY: test-overlay-resources
test-overlay-resources: $(HOST_BUILD_DIR)/test_overlay_resources
	$(STAGE_TIMER) global test-host -- $(HOST_BUILD_DIR)/test_overlay_resources

# Host-only probes. Production binaries have neither counters nor reference paths.
RESOURCE_FLAGS := -DPTC_RESOURCE_TEST -O2 -ffunction-sections -fdata-sections
RESOURCE_FONT := third_party/fonts/noto-sans-sc/NotoSansSC-Regular.ttf
RESOURCE_NRO_SRCS := companion/nro/ui_render_primitives.c companion/nro/ui_render_text.c companion/nro/ui_render_components.c companion/nro/ui_render_action_card.c companion/nro/ui_layout.c companion/nro/ui_theme.c companion/ui_language.c tests/ui_preview/preview_font.c tests/runtime_resources/nro.c
$(HOST_BUILD_DIR)/resource_backend: $(COMMON_SRCS) $(THIRD_PARTY_SRCS) $(PLATFORM_HOST_SRCS) $(ORCH_SRCS) tests/runtime_resources/backend.c $(HOST_CONFIG) $(HOST_HEADERS) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) $(filter-out -O2,$(RESOURCE_FLAGS)) -Wl,--gc-sections -o $@ $(filter %.c,$^)

$(HOST_BUILD_DIR)/resource_nro: $(RESOURCE_NRO_SRCS) tests/runtime_resources/shadow_reference.inc $(HOST_CONFIG) $(HOST_HEADERS) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) $(RESOURCE_FLAGS) -D_POSIX_C_SOURCE=200809L -DPTC_UI_PREVIEW_ANIM_CLOCK_MS=1024000 -Itests/ui_preview -Wl,--gc-sections -o $@ $(RESOURCE_NRO_SRCS) -lm

$(HOST_BUILD_DIR)/resource_overlay: tests/runtime_resources/overlay.cpp tests/runtime_resources/wrap_reference.inc $(HOST_BUILD_DIR)/overlay_preview_core.o $(HOST_CONFIG) $(HOST_HEADERS) | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CXX) -std=c++17 -Wall -Wextra -Werror -Wno-unused-function -I. $(RESOURCE_FLAGS) -Wl,--gc-sections -o $@ tests/runtime_resources/overlay.cpp $(HOST_BUILD_DIR)/overlay_preview_core.o -lm

.PHONY: test-runtime-resources
test-runtime-resources: $(HOST_BUILD_DIR)/resource_backend $(HOST_BUILD_DIR)/resource_nro $(HOST_BUILD_DIR)/resource_overlay
	$(STAGE_TIMER) global test-host -- python3 tests/runtime_resources/run.py $(HOST_BUILD_DIR) $(RESOURCE_FONT)
test-host: test-runtime-resources

$(HOST_BUILD_DIR)/test_loop_clock: tests/c/test_loop_clock.c companion/nro/loop_clock.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -o $@ $<

.PHONY: test-loop-clock
test-loop-clock: $(HOST_BUILD_DIR)/test_loop_clock
	$(STAGE_TIMER) global test-host -- $<
test-host: test-loop-clock

$(HOST_BUILD_DIR)/test_audio_lifecycle: tests/audio/test.c tests/audio/switch.h companion/nro/ptc_audio.c companion/nro/ptc_audio.h companion/nro/ptc_audio_data.h | $(HOST_BUILD_DIR)
	$(STAGE_TIMER) global test-compile -- $(HOST_CC) $(HOST_CFLAGS) -D__SWITCH__ -Itests/audio -o $@ tests/audio/test.c companion/nro/ptc_audio.c

.PHONY: test-audio-lifecycle
test-audio-lifecycle: $(HOST_BUILD_DIR)/test_audio_lifecycle
	$(STAGE_TIMER) global test-host -- $<
test-host: test-audio-lifecycle
