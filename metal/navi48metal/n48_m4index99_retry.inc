/* Ray fallback has already removed its pNext additions if creation failed. */
if(r!=VK_SUCCESS && m99Attempt) {
    dci.pNext=m99Next;dci.enabledExtensionCount=m99Ext;ef.robustBufferAccess=m99Robust;m99Attempt=NO;
    r=vkCreateDevice(N48R.pd,&dci,NULL,&N48R.dev);
}
n48_m99_robust_indices=r==VK_SUCCESS && m99Attempt;
