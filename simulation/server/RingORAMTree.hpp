// server.cpp

#include <cstring>
#include <iostream>
#include <sys/stat.h>
#include <fcntl.h>
#include <unistd.h>
#include <cmath>
#include <vector>
#include <bitset>

#pragma once

// #define SEED_BITS 128;


class RingORAMTree {

    private:

        //heigth of the tree (composed of L+1 levels)
        size_t L;
        //block size in BYTES
        size_t B;
        //real blocks per bucket
        size_t Z;
        //dummy blocks per bucket
        size_t S;
        //seed size in bits
        size_t seed_bits;

        //metadata size per bucket IN BYTES
        size_t metadata_size; 
        //bucket size IN BYTES
        size_t bucket_size;
        //tree size in BYTES
        size_t tree_size;

        //number of leaves
        size_t number_leaves;

        //file storage the instance of class refers to
        int fd;

        //number of bytes the countain the counter of the accesses to the bucket (we include here the padding bits needed to have metadata blocks size multiple of 8 bits)
        size_t counter_size_bytes;
        //bits inside the bytes with the counter that are used insted for validity bits
        size_t counter_bits_to_discard;
        //what we have add to counter to implement counter++. it is =2^counter_bits_to_discard
        size_t plus_1_of_counter;

        //variable that throw and error is a resuffle is started by reading blocks of a bucket but not end (bucket is not overwritten)
        bool reshuffle_in_progress = false;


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


        //deallocate the file descriptor "fd" with the system call close()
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



        void read_from_file(std::string & buffer, size_t data_length, size_t data_offset){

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



        void write_on_file(std::string & content, size_t content_length, size_t offset){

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





        //validity_bit_id in [0, Z+S-1]
        void update_counter_and_validity_bit(size_t bucket_id, size_t validity_bit_id){

            //IMPLEMENTING COUNTER++
            size_t bucket_offset = bucket_id * bucket_size;
            
            std::string counter_content;
            read_from_file(counter_content, counter_size_bytes, bucket_offset);

            // std::cout<<"\nvalidity to update "<<validity_bit_id<<std::endl;

            size_t counter = 0;
            for(size_t i = 0; i<counter_content.size(); i++){ //this for concatenate the binary content of the read bytes to read them as a single number

                counter <<=8; //shift of 8 bits
                counter|= (unsigned char)counter_content[i];
            }

            // std::cout<<"old counter "<<counter<<std::endl;

            // std::cout<<"\nCOUNTER "<<counter<<std::endl;

            counter += plus_1_of_counter;

            // std::cout<<"COUNTER +1 "<<counter<<std::endl;
            // std::cout<<"plus_1_of_counter "<<plus_1_of_counter<<std::endl;

            //UPDATE VALIDITY BIT
            if(validity_bit_id < counter_bits_to_discard){
                //the validity bit we are interested in is in the bytes we already read from the file
                size_t mask_validity_bit = 1ULL<<(counter_bits_to_discard - validity_bit_id -1); //plus_1_of_counter - validity_bit_id - 1; //= pow(2, counter_bits_to_discard - validity_bit_id - 1);

                if((counter | mask_validity_bit) == counter){
                    std::cerr<<"LEAKAGE: block is read twice"<<std::endl;
                    exit(EXIT_FAILURE);
                }
                counter |= mask_validity_bit;

            }
            else{
                //we need to read from the file the byte containing the validity bit we are interested in.
                size_t validity_offset = bucket_offset + counter_size_bytes + std::floor((double)(validity_bit_id - counter_bits_to_discard)/8);

                std::string validity_content;
                read_from_file(validity_content, 1, validity_offset); //read just one byte
                unsigned char mask_validity_bit = 1ULL<<(8 - (validity_bit_id - counter_bits_to_discard)%8 - 1); //pow(2, 8 - (validity_bit_id - counter_bits_to_discard)%8 - 1);

                // std::cout<<"old validity ";
                // unsigned char val = validity_content[0];
                // std::cout<<(unsigned int)val<<" "<<std::endl;
                // std::cout<<"mask_validity_bit "<<(unsigned int)mask_validity_bit<<std::endl;
                

                if((validity_content[0] | mask_validity_bit) == validity_content[0]){
                    std::cerr<<"LEAKAGE: block is read twice"<<std::endl;
                    exit(EXIT_FAILURE);
                }
                validity_content[0] |= mask_validity_bit;

                // std::cout<<"new validity ";
                // val = validity_content[0];
                // std::cout<<(unsigned int)val<<" "<<std::endl;
                

                //write on the file the new byte with the updated validity bit
                write_on_file(validity_content, 1, validity_offset);

            }

            //WRITE BACK THE NEW COUNTER
            for(long long int i = counter_size_bytes-1; i>=0; i--){
                counter_content[i] = (unsigned char) counter & 255;
                counter >>=8;
            }

            //write back these new value for counter (and possibly the updated validity bit)
            write_on_file(counter_content, counter_size_bytes, bucket_offset);

        }


        void XOR_of_two_strings(std::string & s1, std::string & s2, std::string & s_out){

            if(s1.size() != s2.size()){
                std::cerr<<"ERROR: required XOR between strings with different lengths"<<std::endl;
                exit(EXIT_FAILURE);
            }
            if(s1.size() != s_out.size()){
                s_out.resize(s1.size());
            }
                
            for(size_t i=0; i<s1.size(); i++){
                s_out[i] = (unsigned char) s1[i]^s2[i];
            }

        }



        void get_non_read_block_positions(size_t bucket_offset, std::vector<size_t> & blocks_pos){

            std::string metadata_buff;

            blocks_pos.clear();

            if(counter_bits_to_discard == 0){
                size_t bytes_to_read = (std::ceil((double)(Z+S)/8));
                read_from_file(metadata_buff, bytes_to_read, bucket_offset + counter_size_bytes);

                size_t validity_bits_checked = 0;
                for(size_t i=0; i<bytes_to_read; i++){

                    for(int j=7; j>=0 && validity_bits_checked<Z+S; j--){
                        if(((metadata_buff[i]>>j) & 1) == 0){
                            blocks_pos.push_back(validity_bits_checked);
                        }
                        validity_bits_checked++;
                    }
                }
            }
            else{

                size_t bytes_to_read = (std::ceil((double)(Z+S-counter_bits_to_discard)/8))+1; //+1 because we read thelast byte of the counter
                read_from_file(metadata_buff, bytes_to_read, bucket_offset + counter_size_bytes - 1);

                size_t validity_bits_checked = 0;

                //we first analyse the bits stored in the last byte of the counter
                for(int j=counter_bits_to_discard -1; j>=0 && validity_bits_checked<Z+S; j--){
                    if(((metadata_buff[0]>>j) & 1) == 0){
                        blocks_pos.push_back(validity_bits_checked);
                    }
                    validity_bits_checked++;
                }

                for(size_t i=1; i<bytes_to_read; i++){
                    for(int j=7; j>=0 && validity_bits_checked<Z+S; j--){
                        if(((metadata_buff[i]>>j) & 1) == 0){
                            blocks_pos.push_back(validity_bits_checked);
                        }
                        validity_bits_checked++;
                    }
                }
            }
        }




    public:

        //empty constructor
        RingORAMTree(){}    


        //contructor method // L = ceil(log_2(2n/A)); log_n = ceil(log_2 (n))
        RingORAMTree(size_t L, size_t B, size_t Z, size_t S, size_t log_n, size_t seed_bits){

            if(L==0 || B==0 || Z==0 || S==0 || log_n == 0){
                std::cerr<<"invalid Ring ORAM tree parameters "<<std::endl;
                exit(EXIT_FAILURE);
            }

            this->L = L;
            this->B = B;
            this->Z = Z;
            this->S = S;
            this->seed_bits = seed_bits;

            //number of nodes of the tree
            size_t number_of_nodes = (1ULL<<L+1)-1;  //= pow(2, L+1)-1;

            //metadata size per bucket
            // log S + 2(Z+S) + Z log n + 128 bits
            size_t metadata_first_part_bits = std::ceil(std::log2((double)S)) + Z+S;
            size_t metadata_first_part_bytes = std::ceil((double)metadata_first_part_bits/8);

            //useful for update of counter and validity bits
            size_t counter_size_bits = std::ceil(std::log2((double)S)) + metadata_first_part_bytes*8 - metadata_first_part_bits;
            size_t counter_size_bytes = std::ceil((double)counter_size_bits/8);
            size_t counter_bits_to_discard = counter_size_bytes * 8 - counter_size_bits;
            size_t plus_1_of_counter = 1ULL<<counter_bits_to_discard; //= pow(2,counter_bits_to_discard);

            size_t metadata_second_part_bits = Z+S + Z * log_n + seed_bits;
            size_t metadata_second_part_bytes = std::ceil((double)metadata_second_part_bits/8);

            size_t metadata_size_bytes = metadata_first_part_bytes + metadata_second_part_bytes;

            //total bucket size = metadata + (Z+S)B bits
            size_t bucket_size = metadata_size_bytes + (Z+S)*B;
            //total tree size
            size_t tree_size = bucket_size * number_of_nodes;
            //number of leaves of the tree
            size_t number_leaves = 1ULL<<L; //= pow(2, L);

            this->metadata_size = metadata_size_bytes;
            this->bucket_size = bucket_size;
            this->tree_size = tree_size;
            this->number_leaves = number_leaves;

            this->counter_size_bytes = counter_size_bytes;
            this->counter_bits_to_discard = counter_bits_to_discard;
            this->plus_1_of_counter = plus_1_of_counter;

        }



        void initialize_tree_instance(size_t L, size_t B, size_t Z, size_t S, size_t log_n, size_t seed_bits){

            if(L==0 || B==0 || Z==0 || S==0 || log_n == 0){
                std::cerr<<"invalid Ring ORAM tree storage parameters "<<std::endl;
                exit(EXIT_FAILURE);
            }

            this->L = L;
            this->B = B;
            this->Z = Z;
            this->S = S;
            this->seed_bits = seed_bits;

            // std::cout<<"inizializing with L "<<L<< " B "<<B<<" Z "<<Z<<" S "<<S<<" seed_bits "<<seed_bits<<std::endl;

            //number of nodes of the tree
            size_t number_of_nodes = (1ULL<<L+1)-1;  //= pow(2, L+1)-1;

            //metadata size per bucket
            // log S + 2(Z+S) + Z log n + 128 bits
            size_t metadata_first_part_bits = std::ceil(std::log2((double)S)) + Z+S;
            size_t metadata_first_part_bytes = std::ceil((double)metadata_first_part_bits/8);

            //useful for update of counter and validity bits
            size_t counter_size_bits = std::ceil(std::log2((double)S)) + metadata_first_part_bytes*8 - metadata_first_part_bits;
            size_t counter_size_bytes = std::ceil((double)counter_size_bits/8);
            size_t counter_bits_to_discard = counter_size_bytes * 8 - counter_size_bits;
            size_t plus_1_of_counter = 1ULL<<counter_bits_to_discard; //= pow(2,counter_bits_to_discard);

            size_t metadata_second_part_bits = Z+S + Z * log_n + seed_bits;
            size_t metadata_second_part_bytes = std::ceil((double)metadata_second_part_bits/8);

            size_t metadata_size_bytes = metadata_first_part_bytes + metadata_second_part_bytes;

            //total bucket size = metadata + (Z+S)B bits
            size_t bucket_size = metadata_size_bytes + (Z+S)*B;
            //total tree size
            size_t tree_size = bucket_size * number_of_nodes;
            //number of leaves of the tree
            size_t number_leaves = 1ULL<<L; //= pow(2, L);

            this->metadata_size = metadata_size_bytes;
            this->bucket_size = bucket_size;
            this->tree_size = tree_size;
            this->number_leaves = number_leaves;

            this->counter_size_bytes = counter_size_bytes;
            this->counter_bits_to_discard = counter_bits_to_discard;
            this->plus_1_of_counter = plus_1_of_counter;

        }

        size_t get_bucket_size(){
            return bucket_size;
        }

        size_t get_number_levels(){
            return L+1;
        }

        size_t get_Z(){
            return Z;
        }

        size_t get_B(){
            return B;
        }


        void create_tree(std::string & filename){

            //create a file with that size
            int fd = open_file(filename);
            //the size is indicated in bytes
            allocate_file(fd, tree_size); 
            this->fd = fd;
        }

        void load_tree(std::string & filename){

            std::cout<<"loaded the tree stored on file "<<filename<<std::endl;

            int fd = open_file(filename);
            this->fd = fd;
        }

        void shutdown(){
            close_file(fd);
        }


        //we assume the client sent the whole block, by also resetting the access counter and the validity bits
        //bucket id starts from 0 and assigned follow BFS order
        int fill_bucket(size_t bucket_id, std::string & new_content){

            if(new_content.size() != bucket_size){
                std::cerr<<"ERROR: the new content of the bucket is too short "<<std::endl;
                return -1;
            }

            size_t offset = bucket_id*bucket_size;

            write_on_file(new_content, bucket_size, offset);

            return 0;

        }


        //path id goes from 0 to 2^L-1
        int get_path_metadata(size_t path_id, std::vector<std::string> & metadata){

            if(reshuffle_in_progress){
                std::cerr<<"ERROR: reshuffle in progress, cannot start an access operation "<<std::endl;
                return -1;
            }

            if(path_id >= number_leaves){
                std::cerr<<"ERROR: invalid path id "<<std::endl;
                return -1;
            }

            size_t path_len = L; 
            std::bitset<64> binary_path(path_id);


            size_t parent_id = 0;
            
            //IN MULTITHREAD APPLICATIONS PREAD OPERATIONS CAN BE PARALLELIZED
            std::string root_buff_metadata;
            read_from_file(root_buff_metadata, metadata_size, 0);
            metadata.push_back(root_buff_metadata);

            for(long long int i=path_len-1; i>=0; i--){

                size_t child_id = (parent_id<<1) + 1 + binary_path[i]; //<<1 = *2
                
                std::string child_buff_metadata;
                read_from_file(child_buff_metadata, metadata_size, child_id * bucket_size);
                metadata.push_back(child_buff_metadata);

                parent_id = child_id;

            }

            return 0;
        }
        

        //xor== true -> use the xor and blocks will contain only one block, if xor==false -> return all the blocks explicitely
        //blocks_pos goes from 0 to (Z+S-1) and indicate the position of the block inside the bucket (0 = first, 1=second, etc)
        int get_path_blocks(size_t path_id, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks, bool xor_blocks){

            if(reshuffle_in_progress){
                std::cerr<<"ERROR: reshuffle in progress, cannot start an access operation "<<std::endl;
                return -1;
            }

            if(path_id >= number_leaves){
                std::cerr<<"ERROR: invalid path id "<<std::endl;
                return -1;
            }

            size_t path_len = L;
            std::bitset<64> binary_path(path_id);

            size_t parent_id = 0;
            std::string root_buff;
            read_from_file(root_buff, B, metadata_size + blocks_pos[0]*B); //CHANGE HERE THE OFFSET
            update_counter_and_validity_bit(parent_id, blocks_pos[0]);

            

            if(xor_blocks){
                for(long long int i=path_len-1; i>=0; i--){

                    size_t child_id = (parent_id<<1) + 1 + binary_path[i]; //<<1 = *2
                    
                    std::string child_buff;
                    read_from_file(child_buff, B, child_id * bucket_size + metadata_size + blocks_pos[path_len-i]*B);
                    update_counter_and_validity_bit(child_id, blocks_pos[path_len-i]);

                    //IMPLEMENTING THE XOR BETWEEN 2 STRINGS

                    XOR_of_two_strings(root_buff, child_buff, root_buff); //XOR

                    parent_id = child_id;
                }

                blocks.push_back(root_buff);
            }
            else{
                
                blocks.push_back(root_buff);
                for(long long int i=path_len-1; i>=0; i--){

                    size_t child_id = (parent_id<<1) + 1 + binary_path[i]; //<<1 = *2
                    
                    std::string child_buff;
                    read_from_file(child_buff, B, child_id * bucket_size + metadata_size + blocks_pos[path_len-i]*B);
                    update_counter_and_validity_bit(child_id, blocks_pos[path_len-i]);

                    blocks.push_back(child_buff);

                    parent_id = child_id;
                }
            }

            return 0;
        }


        //block level identify which is the block along the path we want to reshuffle and is between 0 and L
        int start_bucket_early_reshuffle(size_t path_id, size_t bucket_level, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks){

            if(path_id >= number_leaves){
                std::cerr<<"ERROR: invalid path id "<<std::endl;
                return -1;
            }

            reshuffle_in_progress = true;

            size_t bucket_id = (path_id >> L - bucket_level) + (1ULL<<bucket_level) -1; //id*bucket_size is where the bucket start in the file storage
            size_t bucket_offset = bucket_id * bucket_size;

            //we let the server computing the Z non read blocks of the bucket to early reshuffle
            get_non_read_block_positions(bucket_offset, blocks_pos);
            if(blocks_pos.size() != Z){
                std::cerr<<"ERROR: less than Z non read blocks found during early bucket reshuffle"<<std::endl;
                exit(EXIT_FAILURE);
            }


            for(size_t i=0; i<blocks_pos.size(); i++){
                std::string block_buff;
                read_from_file(block_buff, B, bucket_offset + metadata_size + blocks_pos[i]*B);

                blocks.push_back(block_buff);
            }

            return 0;
        }


        int end_bucket_early_reshuffle(size_t path_id, size_t bucket_level, std::string & new_content){

            if(path_id >= number_leaves){
                std::cerr<<"ERROR: invalid path id "<<std::endl;
                return -1;
            }

            if(!reshuffle_in_progress){
                std::cerr<<"ERROR: overwriting a bucket that was not read before "<<std::endl;
                return -1;
            }

            if(new_content.size() != bucket_size){
                std::cerr<<"ERROR: the new content of the bucket is too short "<<std::endl;
                return -1;
            }

            size_t bucket_id = (path_id >> L - bucket_level) + (1ULL<<bucket_level) -1; //id*bucket_size is where the bucket start in the file storage
            size_t bucket_offset = bucket_id * bucket_size;

            write_on_file(new_content, bucket_size, bucket_offset);

            reshuffle_in_progress = false;

            return 0;
        }

        //block_pos is in [0, Z+S-1]
        int start_path_reshuffle(size_t path_id, std::vector<size_t> & blocks_pos, std::vector<std::string> & blocks){

            if(path_id >= number_leaves){
                std::cerr<<"ERROR: invalid path id "<<std::endl;
                return -1;
            }

            if(blocks_pos.size() != Z*(L+1)){
                std::cerr<<"ERROR:requested less than Z block for bucket reshuffle"<<std::endl;
                return -1;
            }

            reshuffle_in_progress = true;

            for(size_t level=0; level < L+1; level++){
                //SAME SOLUTION THAT EXPLOIT THE BITVECTOR (AS METHODS ABOVE CAN BE EXPLOITED) OR THIS CAN BE EXPLOITED IN THE ABOVE SOLUTIONS
                size_t bucket_id = (path_id >> L - level) + (1ULL<<level) -1; //id*bucket_size is where the bucket start in the file storage
                size_t bucket_offset = bucket_id * bucket_size;

                for(size_t i = 0; i<Z; i++){
                    std::string block_buff;
                    read_from_file(block_buff, B, bucket_offset + metadata_size + blocks_pos[level*Z+i]*B);

                    blocks.push_back(block_buff);
                }

            }

            return 0;
        }


        int end_path_reshuffle(size_t path_id, std::vector<std::string> & new_contents){

            if(path_id >= number_leaves){
                std::cerr<<"ERROR: invalid path id "<<std::endl;
                return -1;
            }

            if(!reshuffle_in_progress){
                std::cerr<<"ERROR: overwriting a path that was not read before "<<std::endl;
                return -1;
            }

            if(new_contents.size() != L+1){
                std::cerr<<"ERROR: less than L+1 buckets passed to overwrite the path "<<std::endl;
                return -1;
            }

            for(size_t level=0; level < L+1; level++){

                if(new_contents[level].size() != bucket_size){
                    std::cerr<<"ERROR: the new content of one of the buckets is too short "<<std::endl;
                    return -1;
                }

                size_t bucket_id = (path_id >> L - level) + (1ULL<<level) -1; //id*bucket_size is where the bucket start in the file storage
                size_t bucket_offset = bucket_id * bucket_size;

                write_on_file(new_contents[level], bucket_size, bucket_offset);

            }
            

            reshuffle_in_progress = false;

            return 0;
        }


};