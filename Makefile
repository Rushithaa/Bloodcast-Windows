.PHONY: check test test-mac test-ui screenshots test-native verify benchmark

verify: check test test-mac test-ui

check:
	blood pkg fetch
	blood check
	blood lint --dead
	python3 -B scripts/sizes.py
	python3 -B benchmarks/workload.py --check
	python3 -B scripts/texts.py check

test:
	blood test
	cd extensions && blood check && blood test

test-mac:
	./tests/native/run.sh

screenshots: test-ui

test-ui:
	./tests/ui/run.sh headless

test-native:
	./tests/ui/run.sh native

benchmark:
	@python3 -B benchmarks/run.py
