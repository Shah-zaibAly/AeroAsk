# Dockerfile for the AeroAsk C++ API (used by Render).
# Build stage: compile the tools, then build the search index from the sample data.
FROM gcc:14 AS build
WORKDIR /app

COPY include ./include
COPY src ./src
COPY sample ./sample

# one-header HTTP library (same version as get_httplib.bat)
RUN mkdir -p third_party && \
    curl -fsSL -o third_party/httplib.h https://raw.githubusercontent.com/yhirose/cpp-httplib/v0.70.0/httplib.h

# libstdc++ is linked statically so the binaries run on the slim image below
ENV CXXFLAGS="-std=c++17 -O2 -pthread -static-libstdc++ -static-libgcc -Iinclude -Ithird_party"
RUN g++ $CXXFLAGS src/ForwardIndex.cpp -o forwardindex && \
    g++ $CXXFLAGS src/InvertedIndex.cpp -o invertedindex && \
    g++ $CXXFLAGS src/BarrelBuilder.cpp -o barrelbuilder && \
    g++ $CXXFLAGS src/AeroServer.cpp src/semantic_embedding.cpp -o aeroserver

# Build the index. To use the full dataset, put Posts.xml in sample/ and change the file name here.
ARG POSTS_FILE=sample/Posts_2000.xml
RUN ./forwardindex "$POSTS_FILE" data/segment && \
    ./invertedindex data/segment && \
    ./barrelbuilder data/segment build balanced 64

# Run stage: only the server and the index.
FROM debian:bookworm-slim
WORKDIR /app
COPY --from=build /app/aeroserver ./aeroserver
COPY --from=build /app/data ./data

# Render sets PORT; 8080 is used when running the image locally.
ENV PORT=8080
EXPOSE 8080
CMD ["sh", "-c", "exec ./aeroserver data/segment ${PORT:-8080}"]
