#include <iostream>
#include <cstring>
#include <unistd.h>
#include <arpa/inet.h>
#include <cerrno>
#include <netinet/tcp.h>

#include "RingORAMTree.hpp"




ssize_t read_n(int sock, void* buf, size_t len) {
    size_t total = 0;
    char* p = (char*)buf;

    while (total < len) {
        ssize_t n = read(sock, p + total, len - total);
        if (n <= 0) return -1;
        total += n;
    }
    return total;
}

uint64_t read_u64(int sock) {
    uint64_t net;

    if (read_n(sock, &net, sizeof(net)) <= 0) {
        throw std::runtime_error("read_u64 failed");
    }

    return be64toh(net);
}

ssize_t send_n(int sock, const void* buf, size_t len) {
    size_t sent = 0;
    const char* p = (const char*)buf;

    while (sent < len) {
        ssize_t n = send(sock, p + sent, len - sent, 0);
        if (n <= 0) return -1;
        sent += n;
    }
    return sent;
}


void send_u64(int sock, uint64_t v) {
    uint64_t net = htobe64(v);

    if (send_n(sock, &net, sizeof(net)) != sizeof(net)) {
        throw std::runtime_error("send_u64 failed");
    }
}


int main(int argc, char* argv[]) {


    if(argc !=2){
        std::cout<<"main PORT"<<std::endl; //B must be passed in bytes
        return 0;
    }


    int server_fd, new_socket;
    struct sockaddr_in address;
    int opt = 1; //FORZA IL RIUSO DELL'IP O DELLA PORTA?
    int addrlen = sizeof(address);

    int PORT = atoi(argv[1]);

    server_fd = socket(AF_INET, SOCK_STREAM, 0);
    if (server_fd == 0) {
        perror("socket failed");
        exit(EXIT_FAILURE);
    }

    setsockopt(server_fd, SOL_SOCKET, SO_REUSEADDR, &opt, sizeof(opt));

    address.sin_family = AF_INET;
    address.sin_addr.s_addr = INADDR_ANY;
    address.sin_port = htons(PORT);

    if (bind(server_fd, (struct sockaddr *)&address, sizeof(address)) < 0) {
        perror("bind failed");
        exit(EXIT_FAILURE);
    }

    

    while(true){

        if (listen(server_fd, 3) < 0) {
            perror("listen");
            exit(EXIT_FAILURE);
        }

        std::cout << "Server listening on the port " << PORT << std::endl;

        new_socket = accept(server_fd, (struct sockaddr *)&address, (socklen_t*)&addrlen); //block here until a connection request arrive
        if (new_socket < 0) {
            perror("accept");
            exit(EXIT_FAILURE);
        }


        int flag = 1;
        if (setsockopt(new_socket,IPPROTO_TCP,TCP_NODELAY,&flag,sizeof(flag)) < 0) {
            std::cerr << "Cannot enable TCP_NODELAY: "<< std::strerror(errno) << '\n';
            close(new_socket);
            return -1;
        }


        bool disconnect = false;


        RingORAMTree tree;

        while(!disconnect){

            char request;

            if (read_n(new_socket, &request, 1) <= 0) {
                close(new_socket);
                return -1;
            }

            switch (request) {
                case 'a': {
                    disconnect = true;
                    tree.shutdown();
                    close(new_socket);
                    std::cout << "closing the connection with the client" << std::endl;
                    break;
                }

                case 'b': {//create the tree and initialize the setting

                    uint64_t L = read_u64(new_socket);
                    uint64_t B = read_u64(new_socket);
                    uint64_t Z = read_u64(new_socket);
                    uint64_t S = read_u64(new_socket);
                    uint64_t log_n = read_u64(new_socket);
                    uint64_t seed_bits = read_u64(new_socket);

                    uint64_t filename_length = read_u64(new_socket);

                    std::string filename(filename_length, '\0');
                    if (read_n(new_socket, filename.data(), filename_length) <= 0) {
                        throw std::runtime_error("filename read failed");
                    }

                    tree.initialize_tree_instance(L, B, Z, S, log_n, seed_bits);
                    tree.create_tree(filename);

                    uint64_t num_buckets = read_u64(new_socket);

                    uint64_t bucket_size = tree.get_bucket_size();
                    //read for the content of each bucket and overwrite them
                    std::string bucket_content(bucket_size, '\0');
                    for(size_t i=0; i<num_buckets; i++){

                        if (read_n(new_socket, bucket_content.data(), bucket_size) <= 0) {
                            throw std::runtime_error("content read failed");
                        }

                        tree.fill_bucket(i, bucket_content);

                    }

                    break;
                }
                case 'c': {//load a ring oram tree

                    uint64_t L = read_u64(new_socket);
                    uint64_t B = read_u64(new_socket);
                    uint64_t Z = read_u64(new_socket);
                    uint64_t S = read_u64(new_socket);
                    uint64_t log_n = read_u64(new_socket);
                    uint64_t seed_bits = read_u64(new_socket);
                    tree.initialize_tree_instance(L, B, Z, S, log_n, seed_bits);

                    uint64_t filename_length = read_u64(new_socket);

                    std::string filename(filename_length, '\0');
                    if (read_n(new_socket, filename.data(), filename_length) <= 0) {
                        throw std::runtime_error("filename read failed");
                    }
                    
                    tree.load_tree(filename);
                    break;
                }
                case 'd': { //get path metadata

                    uint64_t path_id = read_u64(new_socket);

                    std::vector<std::string> metadata;
                    tree.get_path_metadata(path_id, metadata);

                    for(size_t i=0; i< metadata.size(); i++){
                        send_n(new_socket, metadata[i].data(), metadata[i].length());
                    }

                    break;
                }
                case 'e': { //get path blocks

                    uint64_t path_id = read_u64(new_socket);
                    bool xor_blocks = (bool) read_u64(new_socket); //0 if false, 1 if true

                    // std::cout<<"xor_blocks "<<xor_blocks<<std::endl;

                    std::vector<uint64_t> blocks_pos;
                    size_t levels = tree.get_number_levels();
                    size_t B = tree.get_B();

                    for(size_t i=0; i<levels; i++){
                        uint64_t pos = read_u64(new_socket);
                        blocks_pos.push_back(pos);
                    }

                    std::vector<std::string> blocks;
                    tree.get_path_blocks(path_id, blocks_pos, blocks, xor_blocks);

    
                    for(size_t i=0; i< blocks.size(); i++){
                        send_n(new_socket, blocks[i].data(), B);
                    }

                    break;
                }
                case 'f': { //start path reshuffle

                    uint64_t path_id = read_u64(new_socket);

                    std::vector<uint64_t> blocks_pos;
                    size_t levels = tree.get_number_levels();
                    size_t Z = tree.get_Z();
                    size_t B = tree.get_B();

                    for(size_t i=0; i<levels*Z; i++){
                        uint64_t pos = read_u64(new_socket);
                        blocks_pos.push_back(pos);
                    }

                    std::vector<std::string> blocks;
                    tree.start_path_reshuffle(path_id, blocks_pos, blocks);
    
                    for(size_t i=0; i< blocks.size(); i++){
                        send_n(new_socket, blocks[i].data(), B); 
                    }

                    break;
                }
                case 'g': { //end path reshuffle

                    uint64_t path_id = read_u64(new_socket);

                    std::vector<std::string> new_contents;

                    size_t levels = tree.get_number_levels();
                    size_t bucket_size = tree.get_bucket_size();

                    std::string bucket_content(bucket_size, '\0');
                    for(size_t i=0; i<levels; i++){

                        if (read_n(new_socket, bucket_content.data(), bucket_size) <= 0) {
                            throw std::runtime_error("content read failed");
                        }

                        new_contents.push_back(bucket_content);
                    }

                    tree.end_path_reshuffle(path_id, new_contents);

                    break;
                }
                case 'h': { //start bucket early reshuffle

                    uint64_t path_id = read_u64(new_socket);
                    uint64_t bucket_level = read_u64(new_socket);

                    std::vector<size_t> blocks_pos; //exactly Z elements
                    std::vector<std::string> blocks_content; //exactly Z elements of size B
                    tree.start_bucket_early_reshuffle(path_id, bucket_level, blocks_pos, blocks_content);

                    size_t B = tree.get_B();

                    for(size_t i=0; i<blocks_pos.size(); i++){
                        send_u64(new_socket, blocks_pos[i]);
                    }

                    for(size_t i=0; i< blocks_content.size(); i++){
                        send_n(new_socket, blocks_content[i].data(), B); 
                    }

                    break;
                }
                case 'i': { //end bucket early reshuffle

                    uint64_t path_id = read_u64(new_socket);
                    uint64_t bucket_level = read_u64(new_socket);

                    size_t bucket_size = tree.get_bucket_size();
                    std::string bucket_content(bucket_size, '\0');
                    if (read_n(new_socket, bucket_content.data(), bucket_size) <= 0) {
                        throw std::runtime_error("content read failed");
                    }

                    tree.end_bucket_early_reshuffle(path_id, bucket_level, bucket_content);

                    break;
                }
                default:{
                    std::cout << "Error: wrong message received "<<request<<std::endl;;
                    exit(EXIT_FAILURE);
                    break;
                }
            }

        }

        

    }
    
    close(server_fd);
    

    return 0;

}