# Compile the existing host runner against a separate, marked GSU image.
# Invoke from tools/gpu/run.sh. No changed flags on game or host binaries.
include tools/host/core.mk

$(OUT)/grab: $(RUNTIME) $(GUEST) $(OUT)/port/game.o $(OUT)/capture.o $(OUT)/marked.o
	@$(CXX) $^ -lz -o $@

$(OUT)/capture.o: tools/host/main.c tools/gpu/spans.h
	@mkdir -p $(@D)
	@cp $< $(OUT)/capture.c
	@$(CC) $(FLAGS) -Itools/gpu -DSF_SPAN_CHECK -c $(OUT)/capture.c -o $@

$(OUT)/marked.o: $(OUT)/marked.c
	@$(CC) $(FLAGS) -c $< -o $@

-include $(OUT)/capture.d $(OUT)/marked.d
