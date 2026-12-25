#!/bin/sh
# Run at repository root with IDF_PATH pointing to ESP-IDF 5.5 and CC set to clang.
set -eu
E=$(mktemp -d)
trap 'rm -rf "$E"' EXIT
F=firmware
C=$F/common/provisioning/esp
T=${IDF_PATH:?}/components/bt/host/nimble/nimble/ext/tinycrypt
for b in hv4 twatch;do
 if [ "$b" = hv4 ];then
 args="-DPTOB_HV4=1 -I$F/w12/main -I$F/w12/main/rc8 $F/w12/main/lora_core.c $F/w12/main/esp_lora/lora_receiver_watch.c"
 else args="-DPTOB_TWATCH=1 -I$F/twatch/main -I$F/n30/main $F/twatch/main/lora_core.c $F/n30/main/lora_thermal.c"
 fi
 "${CC:-clang}" -O1 -g -Wall -Wextra -Werror -Wno-default-const-init-var-unsafe -fsanitize=address,undefined -fno-sanitize-recover=all -std=c11 -I$C -I$F/t096/include -I$F/t096/protocol -I$T/include -DPTOB_ESP_P1=1 -DPTOB_ESP_LORA_PROFILES=1 -DR2_LORA_DUAL_PROFILE=1 -DR2_LORA_LR62=1 -DR2_LORA_PASSIVE_SLOW=1 -DR2_LORA_FIXED500_EXPERIMENT=1 -DR2_LORA_FIXED500_EVENT_DELAY_NS=102500000 $args $C/lr62_test.c $F/w12/main/esp_lora/lora_passive_core.c $F/t096/protocol/lora_passive.c $F/w12/main/r2/r2-g1/group_auth.c $F/w12/main/g1_hmac.c $T/src/sha256.c $T/src/utils.c -o $E/test-$b
 $E/test-$b
done
