#include <iostream>
#include <algorithm>
#include <random>
#include <fstream>
#include <cstddef>
#include <cstdio>
#include <sys/stat.h>
#include <boost/math/distributions/poisson.hpp>
#include <sdsl/bit_vectors.hpp>
#include <sdsl/vectors.hpp>



class File_manager{

    private:

        int fd_buckets = -1;
        int fd_blocks = -1;

        std::string filename_blocks;

        int open_file(std::string filename){

            //create the file if it does not exist
            FILE* f = std::fopen(filename.data(), "a"); //a mode because creates a new file if does not exists, but do not destroy content if exists
            if(!f) {
                std::perror("File opening failed");
                exit(EXIT_FAILURE);
            }
            std::fclose(f);

            // https://linux.die.net/man/3/open
            int fd = open(filename.data(), O_RDWR);
            if(fd == -1){
                std::cerr<<"ERROR IN THE OPENING OF THE FILE"<<std::endl;
                std::cerr << "opening failure: " << std::strerror(errno) << '\n';
                exit(EXIT_FAILURE);
            }

            std::cout << "file opened " << std::endl;

            return fd;
        }   

        void close_file(int fd){
            // https://linux.die.net/man/3/close
            int closed = close(fd);
            if(closed == -1){
                std::cerr<<"ERROR IN THE CLOSING OF THE FILE"<<std::endl;
                std::cerr << "opening failure: " << std::strerror(errno) << '\n';
                exit(EXIT_FAILURE);
            }
            std::cout << "file closed " << std::endl;
        }

        void allocate_file(int fd, size_t space){
            // https://man7.org/linux/man-pages/man2/fallocate.2.html - nonportable, Linux-specific system call
            // int alloc = fallocate(fd, 0, offset, compressed_space); //Allocating disk space (mode = 0)
            //https://man7.org/linux/man-pages/man3/posix_fallocate.3.html - portable
            int alloc = posix_fallocate(fd, 0, space); 
            if(alloc){
                std::cerr<<"ERROR IN THE ALLOCATION OF THE FILE"<<std::endl;
                std::cerr << "allocation failure: " << std::strerror(errno) << '\n';
                exit(EXIT_FAILURE);
            }
            std::cout << "space allocated " << std::endl;
        }


        void read_from_file(int fd, std::string & buffer, size_t data_length, size_t data_offset){


            buffer.resize(data_length); 

            char * reading_data = buffer.data();
            size_t reading_length = data_length;
            size_t reading_offset = data_offset;

            ssize_t read;
            do{
                //https://linux.die.net/man/2/pread
                read = pread(fd, reading_data, reading_length, reading_offset);

                if (read < 0) {
                    int e = errno;
                    if (e == EINTR) continue;
                    std::cerr<<"ERROR reading the metadata "<< std::strerror(e)<<std::endl;
                    exit(EXIT_FAILURE);
                }
                if(read == 0){
                    std::cerr<<"ERROR: unexpected EOF: partial reading of metadata. need to read  "<<reading_length<<" bytes "<<std::endl;
                    exit(EXIT_FAILURE);
                }

                reading_data += read;
                reading_length -= read;
                reading_offset += read;
                
            }while(reading_length>0);

        }



        void write_on_file(int fd, std::string & content, size_t content_length, size_t offset){

            char * writing_data = content.data();
            size_t writing_length = content_length;
            size_t writing_offset = offset;
            
            //write the current block (possibly composed by more strings) on file
            ssize_t wrote;
            do{
                //https://linux.die.net/man/2/pwrite
                wrote = pwrite(fd, writing_data, writing_length, writing_offset);

                if (wrote < 0) {
                    int e = errno;
                    if (e == EINTR) continue;
                    std::cerr<<"ERROR writing on file "<< std::strerror(e)<<std::endl;
                    exit(EXIT_FAILURE);
                }
                if(wrote == 0){
                    std::cerr<<"ERROR:  partial writing of content "<<std::endl;
                    exit(EXIT_FAILURE);
                }

                writing_data += wrote;
                writing_length -= wrote;
                writing_offset += wrote;

            }while(writing_length>0);

        }


        void inizialize_bucket_counter(size_t num_blocks, size_t L, size_t Z){

            size_t num_nodes = (1ULL<<(L+1))-1;
            std::string zero_counter; 

            for(size_t i=0; i< sizeof(size_t); i++){
                zero_counter.push_back((unsigned char)0);
            }

            for(size_t i=0; i< num_nodes; i++){
                write_on_file(fd_buckets, zero_counter, sizeof(size_t), i*sizeof(size_t)*(Z+1));
            }
        }

        void define_buckets_content(size_t num_blocks, std::vector<size_t> & stash_block_ids, sdsl::int_vector<>& position_map, size_t Z, size_t L){


            for(size_t i=0; i<num_blocks; i++){

                long long int node_id = position_map[i] + (1ULL<<L)-1;

                while(node_id >=0){


                    size_t node_offset = node_id*sizeof(size_t)*(Z+1);

                    std::string counter_blocks_per_node;
                    read_from_file(fd_buckets, counter_blocks_per_node, sizeof(size_t), node_offset);

                    size_t counter=0;
                    for(size_t j=0; j<sizeof(size_t); j++){
                        counter<<=8;
                        counter |= (unsigned char) counter_blocks_per_node[j];
                    } 

                    if(counter == Z){
                        if (node_id == 0) {
                            node_id = -1;
                        } else {
                            node_id = (node_id - 1) / 2;
                        }
                    }
                    else{

                        counter++;

                        std::string new_counter_value;
                        for(size_t j=0; j<sizeof(size_t); j++){
                            new_counter_value.push_back((unsigned char) 0);
                            new_counter_value.back() |= counter>>((sizeof(size_t)-j-1)*8);
                        } 


                        write_on_file(fd_buckets, new_counter_value, sizeof(size_t), node_offset);

                        size_t writing_offset = node_offset + counter * sizeof(size_t); //+1 because we hae to skip counter bits

                        std::string string_block_id;

                        for(size_t j=0; j<sizeof(size_t); j++){
                            string_block_id.push_back((unsigned char) 0);
                            string_block_id.back() |= i>>((sizeof(size_t)-j-1)*8);
                        } 


                        write_on_file(fd_buckets, string_block_id, sizeof(size_t), writing_offset);

                        break;
                    }

                }

                if(node_id < 0){
                    stash_block_ids.push_back(i);
                    std::cout<<"in stash "<<i<<std::endl;
                }
            }
        }


        void get_bucket_metadata(size_t bucket_id, size_t & counter, std::vector<size_t> & blocks_ids, size_t Z){

            std::string bucket_info;
            read_from_file(fd_buckets, bucket_info, sizeof(size_t)*(Z+1), bucket_id*sizeof(size_t)*(Z+1));

            size_t tmp_counter = 0;
            for(size_t i = 0; i<sizeof(size_t); i++){ //this for concatenate the binary content of the read bytes to read them as a single number
                tmp_counter <<=8; //shift of 8 bits
                tmp_counter|= bucket_info[i];
            }

            
            for(size_t i = 0; i< tmp_counter; i++){

                size_t block_id = 0;

                for(size_t j = 0; j<sizeof(size_t); j++){
                    block_id <<=8; //shift of 8 bits
                    block_id|= (unsigned char) bucket_info[j+(i+1)*sizeof(size_t)];
                }
                
                blocks_ids.push_back(block_id);

            }

            counter = tmp_counter;

        }



    
        public:


            void prepare_buckets_content(size_t num_blocks, std::vector<size_t>& stash_block_ids, size_t Z, size_t L, sdsl::int_vector<>& position_map){
               
                this->fd_buckets = open_file("tmp.txt");
                //the size is indicated in bytes
                allocate_file(fd_buckets, sizeof(size_t)*(Z+1)*((1ULL<<(L+1))-1)); 
                inizialize_bucket_counter(num_blocks, L, Z);

                define_buckets_content(num_blocks, stash_block_ids, position_map, Z, L);

                //FOR DEBUG
                // read_bucket_content(num_blocks, L, Z);

            }


            void prepare_block_reading(std::string file_with_blocks){
                this->fd_blocks = open_file(file_with_blocks);

                if (fd_blocks == -1) {
                    throw std::runtime_error(std::string("Cannot open blocks file: ") + std::strerror(errno));
                }

            }


            void get_bucket_info(size_t bucket_id, size_t & counter, std::vector<size_t> & blocks_ids, std::vector<std::string> & blocks_content, size_t B, size_t Z){

                //get the info about bucket i from the file tmp.txt by reading the row i
                get_bucket_metadata(bucket_id, counter, blocks_ids, Z);

                //get the content of the blocks of the bucket
                for(size_t i = 0 ; i< counter; i++){
                    std::string block_content;
                    read_from_file(fd_blocks, block_content, B, blocks_ids[i]*(B+1)); //+1 BECAUSE WE ASSUME BLOCKS ARE SEPARATED BY A \n CHARACTER 
                    blocks_content.push_back(block_content);
                }

            }

            void get_block_content(size_t block_id, size_t B, std::string & block_content){
                read_from_file(fd_blocks, block_content, B, block_id*(B+1));
            }



            void free_file_manager(){
                close_file(fd_buckets);
                close_file(fd_blocks);
                std::remove("tmp.txt");
            }



};