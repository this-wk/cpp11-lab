#include <iostream>

void dowork(int){ std::cout<< "调用了接收int的版本" << std::endl; }
void dowork(void*){ std::cout << "调用了接受指针版本" << std::endl; }

int main(){
    int old_style = 3.14;
    std::cout << "old_style 变成了：" << old_style << std::endl;

    //现代方法
    //int new_style{3.14};

    std::cout << "传入NULL" << std::endl;
    dowork(0);

    std::cout << "传入nullptr" << std::endl;
    dowork(nullptr);
    return 0;
}