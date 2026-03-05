#include <iostream>
void DoDangerousThings(){
    int* leaked_array = new int[100];
    leaked_array[0] = 99;

    int* buffer = new int[5];
    buffer[6] = 123;
    delete[] buffer;
}

int main()
{
    std::cout << "准备执行危险操作。。。" << std::endl;
    DoDangerousThings();
    std::cout << "如果没开asan,就会打印到这里" << std::endl;
    return 0;
}