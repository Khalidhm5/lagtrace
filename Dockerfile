# Step 1: build with all the tools.
FROM ubuntu:26.04 AS build
RUN apt-get update && apt-get install -y --no-install-recommends g++ cmake make && rm -rf /var/lib/apt/lists/*
WORKDIR /lagtrace
COPY CMakeLists.txt ./
COPY src ./src
COPY web ./web
RUN cmake -S . -B build -DBUILD_TESTING=OFF && cmake --build build -j

# Step 2: keep only the finished programs, and do not run as root.
FROM ubuntu:26.04
COPY --from=build /lagtrace/build/lagtrace_server /lagtrace/build/lagtrace_agent /usr/local/bin/
USER nobody
EXPOSE 9000 8080
CMD ["lagtrace_server", "--bind", "0.0.0.0"]
