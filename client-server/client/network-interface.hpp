#include <iostream>
#include <cstring>
#include <unistd.h>
#include <arpa/inet.h>
#include <netinet/tcp.h>
#include <cerrno>



class Network_interface {

    private:

        int sock = 0;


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
    

    public:

        //element_size is in bytes
        Network_interface(){}

        int connect_to(int port, std::string & ip){

            struct sockaddr_in serv_addr;

            if ((sock = socket(AF_INET, SOCK_STREAM, 0)) < 0) {
                std::cout << "Error in the creation of the socket\n";
                return -1;
            }
            serv_addr.sin_family = AF_INET;
            serv_addr.sin_port = htons(port);

            if (inet_pton(AF_INET, ip.data(), &serv_addr.sin_addr) <= 0) {
                std::cout << "Invalid address\n";
                return -1;
            }
            if (connect(sock, (struct sockaddr *)&serv_addr, sizeof(serv_addr)) < 0) {
                std::cout << "Connection failed\n";
                return -1;
            }

            // Disable algorithm of Nagle.
            int flag = 1;
            if (setsockopt( sock, IPPROTO_TCP, TCP_NODELAY, &flag, sizeof(flag)) < 0) {
                std::cerr << "Cannot enable TCP_NODELAY: " << std::strerror(errno) << '\n';
                close(sock);
                return -1;
            }

            return 0;
        }



        int close_connection(){
        
            const char* msg = "a";
            send(sock, msg, strlen(msg), 0);

            close(sock);

            return 0;
        }



        int create_tree(uint64_t L, uint64_t B, uint64_t Z, uint64_t S, uint64_t log_n, uint64_t seed_bits, std::string & storage_filename, uint64_t num_buckets){

            const char msg = 'b';
            send_n(sock, &msg, 1);

            send_u64(sock, L);
            send_u64(sock, B);
            send_u64(sock, Z);
            send_u64(sock, S);
            send_u64(sock, log_n);
            send_u64(sock, seed_bits);


            // filename
            uint64_t fname_len = storage_filename.size();
            send_u64(sock, fname_len);

            send_n(sock, storage_filename.data(), fname_len);

            send_u64(sock, num_buckets);

            return 0;

        }

        int fill_bucket(std::string & bucket_content, uint64_t bucket_size){

            send_n(sock, bucket_content.data(), bucket_size);

            return 0;
        }

        int load_tree(uint64_t L, uint64_t B, uint64_t Z, uint64_t S, uint64_t log_n, uint64_t seed_bits, std::string & filename_storage){

            const char msg = 'c';
            send_n(sock, &msg, 1);

            send_u64(sock, L);
            send_u64(sock, B);
            send_u64(sock, Z);
            send_u64(sock, S);
            send_u64(sock, log_n);
            send_u64(sock, seed_bits);

            uint64_t fname_len = filename_storage.size();
            send_u64(sock, fname_len);

            send_n(sock, filename_storage.data(), fname_len);

            return 0;
        }


        int get_path_metadata(size_t path_id, std::vector<std::string> & metadata, size_t metadata_size, size_t num_buckets){

            const char msg = 'd';
            send_n(sock, &msg, 1);

            send_u64(sock, path_id);

            for(size_t i=0; i<num_buckets; i++){

                std::string content(metadata_size, '\0');

                if (read_n(sock, content.data(), metadata_size) <= 0) {
                    throw std::runtime_error("metadata read failed");
                }

                metadata.push_back(content);
            }
            
            return 0;
        }


        int get_path_blocks(size_t path_id, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks, bool xor_blocks, size_t B){

            const char msg = 'e';
            send_n(sock, &msg, 1);

            send_u64(sock, path_id);
            send_u64(sock, xor_blocks); //0 is false, 1 if true

            //L+1 blocks positions. only one is returned is xor is true
            for(size_t i=0; i<blocks_pos.size(); i++){
                send_u64(sock, blocks_pos[i]);
            }


            if(xor_blocks){//just one block received
                std::string content(B, '\0');
                if (read_n(sock, content.data(), B) <= 0) {
                    throw std::runtime_error("metadata read failed");
                }
                blocks.push_back(content);
            }
            else{//L+1 blocks, one per position in blocks_pos

                for(size_t i=0; i<blocks_pos.size(); i++){
                    std::string content(B, '\0');
                    if (read_n(sock, content.data(), B) <= 0) {
                        throw std::runtime_error("metadata read failed");
                    }
                    blocks.push_back(content);
                }

            }

            return 0;

        }


        int start_path_reshuffle(size_t path_id, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks, size_t B){

            const char msg = 'f';
            send_n(sock, &msg, 1);

            send_u64(sock, path_id);

            for(size_t i=0; i<blocks_pos.size(); i++){//Z*(L+1) blocks are requested 
                send_u64(sock, blocks_pos[i]);
            }

            for(size_t i=0; i<blocks_pos.size(); i++){
                std::string content(B, '\0');
                if (read_n(sock, content.data(), B) <= 0) {
                    throw std::runtime_error("metadata read failed");
                }
                blocks.push_back(content);
            }

            return 0;

        }


        int end_path_reshuffle(size_t path_id, std::vector<std::string> & new_contents, size_t bucket_size){

            const char msg = 'g';
            send_n(sock, &msg, 1);

            send_u64(sock, path_id);

            for(size_t i=0; i<new_contents.size(); i++){
                send_n(sock, new_contents[i].data(), bucket_size);
            }

            return 0;
        }



        int start_bucket_early_reshuffle(size_t path_id, size_t bucket_level, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks, size_t B, size_t Z){

            const char msg = 'h';
            send_n(sock, &msg, 1);

            send_u64(sock, path_id);
            send_u64(sock, bucket_level);

            for(size_t i=0; i<Z; i++){
                uint64_t pos = read_u64(sock);
                blocks_pos.push_back(pos);
            }

            for(size_t i=0; i<Z; i++){
                std::string content(B, '\0');
                if (read_n(sock, content.data(), B) <= 0) {
                    throw std::runtime_error("metadata read failed");
                }
                blocks.push_back(content);
            }


            return 0;
        }


        int end_bucket_early_reshuffle(size_t path_id, size_t bucket_level, std::string & new_content, size_t bucket_size){


            const char msg = 'i';
            send_n(sock, &msg, 1);

            send_u64(sock, path_id);
            send_u64(sock, bucket_level);

            send_n(sock, new_content.data(), bucket_size);

            return 0;

        }




};