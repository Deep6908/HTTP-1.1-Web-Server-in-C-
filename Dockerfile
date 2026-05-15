FROM ubuntu:22.04 AS builder

# Install build dependencies
RUN apt-get update && apt-get install -y cmake g++ make

# Copy source code
WORKDIR /app
COPY . .

# Build the project
RUN cmake -B build -DCMAKE_BUILD_TYPE=Release && cmake --build build -j$(nproc)

# Create minimal runtime image
FROM ubuntu:22.04
WORKDIR /app

# Copy the compiled binary and required assets from the builder stage
COPY --from=builder /app/build/http_server /app/
COPY --from=builder /app/server.conf /app/
COPY --from=builder /app/static /app/static/

EXPOSE 8080

# Run the server
CMD ["./http_server", "--config", "server.conf"]
