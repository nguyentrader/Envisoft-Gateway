################################################################################
# Automatically-generated file. Do not edit!
# Toolchain: GNU Tools for STM32 (14.3.rel1)
################################################################################

# Add inputs and outputs from these tool invocations to the build variables 
C_SRCS += \
../Core/Src/adc.c \
../Core/Src/freertos.c \
../Core/Src/gateway_data.c \
../Core/Src/gpio.c \
../Core/Src/http_post_test_task.c \
../Core/Src/htttp_post_task.c \
../Core/Src/main.c \
../Core/Src/modbus_rtu.c \
../Core/Src/modbus_rtu_task.c \
../Core/Src/modbus_tcp_task.c \
../Core/Src/rtc.c \
../Core/Src/rtc_user.c \
../Core/Src/spi.c \
../Core/Src/stm32f4xx_hal_msp.c \
../Core/Src/stm32f4xx_it.c \
../Core/Src/syscalls.c \
../Core/Src/sysmem.c \
../Core/Src/system_stm32f4xx.c \
../Core/Src/usart.c \
../Core/Src/w5500.c \
../Core/Src/w5500_test_task.c 

OBJS += \
./Core/Src/adc.o \
./Core/Src/freertos.o \
./Core/Src/gateway_data.o \
./Core/Src/gpio.o \
./Core/Src/http_post_test_task.o \
./Core/Src/htttp_post_task.o \
./Core/Src/main.o \
./Core/Src/modbus_rtu.o \
./Core/Src/modbus_rtu_task.o \
./Core/Src/modbus_tcp_task.o \
./Core/Src/rtc.o \
./Core/Src/rtc_user.o \
./Core/Src/spi.o \
./Core/Src/stm32f4xx_hal_msp.o \
./Core/Src/stm32f4xx_it.o \
./Core/Src/syscalls.o \
./Core/Src/sysmem.o \
./Core/Src/system_stm32f4xx.o \
./Core/Src/usart.o \
./Core/Src/w5500.o \
./Core/Src/w5500_test_task.o 

C_DEPS += \
./Core/Src/adc.d \
./Core/Src/freertos.d \
./Core/Src/gateway_data.d \
./Core/Src/gpio.d \
./Core/Src/http_post_test_task.d \
./Core/Src/htttp_post_task.d \
./Core/Src/main.d \
./Core/Src/modbus_rtu.d \
./Core/Src/modbus_rtu_task.d \
./Core/Src/modbus_tcp_task.d \
./Core/Src/rtc.d \
./Core/Src/rtc_user.d \
./Core/Src/spi.d \
./Core/Src/stm32f4xx_hal_msp.d \
./Core/Src/stm32f4xx_it.d \
./Core/Src/syscalls.d \
./Core/Src/sysmem.d \
./Core/Src/system_stm32f4xx.d \
./Core/Src/usart.d \
./Core/Src/w5500.d \
./Core/Src/w5500_test_task.d 


# Each subdirectory must supply rules for building sources it contributes
Core/Src/%.o Core/Src/%.su Core/Src/%.cyclo: ../Core/Src/%.c Core/Src/subdir.mk
	arm-none-eabi-gcc "$<" -mcpu=cortex-m4 -std=gnu11 -g3 -DDEBUG -DUSE_HAL_DRIVER -DSTM32F401xC -DSTM32_THREAD_SAFE_STRATEGY=4 -c -I../Core/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc -I../Drivers/STM32F4xx_HAL_Driver/Inc/Legacy -I../Drivers/CMSIS/Device/ST/STM32F4xx/Include -I../Drivers/CMSIS/Include -I../Core/ThreadSafe -I../Middlewares/Third_Party/FreeRTOS/Source/include -I../Middlewares/Third_Party/FreeRTOS/Source/CMSIS_RTOS_V2 -I../Middlewares/Third_Party/FreeRTOS/Source/portable/GCC/ARM_CM4F -O0 -ffunction-sections -fdata-sections -Wall -fstack-usage -fcyclomatic-complexity -MMD -MP -MF"$(@:%.o=%.d)" -MT"$@" --specs=nano.specs -mfpu=fpv4-sp-d16 -mfloat-abi=hard -mthumb -o "$@"

clean: clean-Core-2f-Src

clean-Core-2f-Src:
	-$(RM) ./Core/Src/adc.cyclo ./Core/Src/adc.d ./Core/Src/adc.o ./Core/Src/adc.su ./Core/Src/freertos.cyclo ./Core/Src/freertos.d ./Core/Src/freertos.o ./Core/Src/freertos.su ./Core/Src/gateway_data.cyclo ./Core/Src/gateway_data.d ./Core/Src/gateway_data.o ./Core/Src/gateway_data.su ./Core/Src/gpio.cyclo ./Core/Src/gpio.d ./Core/Src/gpio.o ./Core/Src/gpio.su ./Core/Src/http_post_test_task.cyclo ./Core/Src/http_post_test_task.d ./Core/Src/http_post_test_task.o ./Core/Src/http_post_test_task.su ./Core/Src/htttp_post_task.cyclo ./Core/Src/htttp_post_task.d ./Core/Src/htttp_post_task.o ./Core/Src/htttp_post_task.su ./Core/Src/main.cyclo ./Core/Src/main.d ./Core/Src/main.o ./Core/Src/main.su ./Core/Src/modbus_rtu.cyclo ./Core/Src/modbus_rtu.d ./Core/Src/modbus_rtu.o ./Core/Src/modbus_rtu.su ./Core/Src/modbus_rtu_task.cyclo ./Core/Src/modbus_rtu_task.d ./Core/Src/modbus_rtu_task.o ./Core/Src/modbus_rtu_task.su ./Core/Src/modbus_tcp_task.cyclo ./Core/Src/modbus_tcp_task.d ./Core/Src/modbus_tcp_task.o ./Core/Src/modbus_tcp_task.su ./Core/Src/rtc.cyclo ./Core/Src/rtc.d ./Core/Src/rtc.o ./Core/Src/rtc.su ./Core/Src/rtc_user.cyclo ./Core/Src/rtc_user.d ./Core/Src/rtc_user.o ./Core/Src/rtc_user.su ./Core/Src/spi.cyclo ./Core/Src/spi.d ./Core/Src/spi.o ./Core/Src/spi.su ./Core/Src/stm32f4xx_hal_msp.cyclo ./Core/Src/stm32f4xx_hal_msp.d ./Core/Src/stm32f4xx_hal_msp.o ./Core/Src/stm32f4xx_hal_msp.su ./Core/Src/stm32f4xx_it.cyclo ./Core/Src/stm32f4xx_it.d ./Core/Src/stm32f4xx_it.o ./Core/Src/stm32f4xx_it.su ./Core/Src/syscalls.cyclo ./Core/Src/syscalls.d ./Core/Src/syscalls.o ./Core/Src/syscalls.su ./Core/Src/sysmem.cyclo ./Core/Src/sysmem.d ./Core/Src/sysmem.o ./Core/Src/sysmem.su ./Core/Src/system_stm32f4xx.cyclo ./Core/Src/system_stm32f4xx.d ./Core/Src/system_stm32f4xx.o ./Core/Src/system_stm32f4xx.su ./Core/Src/usart.cyclo ./Core/Src/usart.d ./Core/Src/usart.o ./Core/Src/usart.su ./Core/Src/w5500.cyclo ./Core/Src/w5500.d ./Core/Src/w5500.o ./Core/Src/w5500.su ./Core/Src/w5500_test_task.cyclo ./Core/Src/w5500_test_task.d ./Core/Src/w5500_test_task.o ./Core/Src/w5500_test_task.su

.PHONY: clean-Core-2f-Src

