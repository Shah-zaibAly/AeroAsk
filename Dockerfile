# Root Dockerfile for deploying the AeroAsk C++ API on Railway.
# Railway builds the Dockerfile at the top of the repo automatically, so no Root Directory
# setting is needed. It builds the same server as AeroAsk-api/Dockerfile.
# Build and run stages use the SAME Debian release (trixie), so the compiled server always
# finds the system libraries it was built against (avoids "GLIBC_2.xx not found" crashes).
FROM debian:trixie AS build
RUN apt-get update && \
    apt-get install -y --no-install-recommends g++ curl ca-certificates && \
    rm -rf /var/lib/apt/lists/*
WORKDIR /app

COPY AeroAsk-api/include ./include
COPY AeroAsk-api/src ./src
COPY AeroAsk-api/sample ./sample

# one-header HTTP library (same version as get_httplib.bat)
RUN mkdir -p third_party && \
    curl -fsSL -o third_party/httplib.h https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.70.0/httplib.h

# libstdc++ is linked statically so the binaries run on the slim image below
ENV CXXFLAGS="-std=c++17 -O2 -pthread -static-libstdc++ -static-libgcc -Iinclude -Ithird_party"
RUN g++ $CXXFLAGS src/ForwardIndex.cpp -o forwardindex && \
    g++ $CXXFLAGS src/InvertedIndex.cpp -o invertedindex && \
    g++ $CXXFLAGS src/BarrelBuilder.cpp -o barrelbuilder && \
    g++ $CXXFLAGS src/AeroServer.cpp src/semantic_embedding.cpp -o aeroserver

# Build the index (lexicon, forward index, inverted index, barrels) from the sample data.
ARG POSTS_FILE=sample/Posts_2000.xml
RUN ./forwardindex "$POSTS_FILE" data/segment && \
    ./invertedindex data/segment && \
    ./barrelbuilder data/segment build balanced 64

# Run stage: only the server and the index.
# Must stay on the same Debian release as the build stage above.
FROM debian:trixie-slim
RUN useradd -m -u 1000 user
WORKDIR /app
COPY --from=build --chown=1000:1000 /app/aeroserver ./aeroserver
COPY --from=build --chown=1000:1000 /app/data ./data
USER user

# Railway sets PORT; 8080 is used when running the image locally.
ENV PORT=8080
EXPOSE 8080
CMD ["sh", "-c", "exec ./aeroserver data/segment ${PORT:-8080}"]
