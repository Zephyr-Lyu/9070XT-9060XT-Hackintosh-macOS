IOReturn Navi48UserClient::doOwnershipDiagnostic(IOExternalMethodArguments*args){
    if(args->scalarInputCount!=2||!args->scalarInput||args->structureInputSize||args->scalarOutputCount||
       !args->structureOutput||args->structureOutputSize!=sizeof(Navi48OwnershipReport)||args->scalarInput[0]>1u)
        return kIOReturnBadArgument;
    Navi48OwnershipReport out{};
    const int rc=n48dcn::ownershipDiagnostic(*owner,(uint32_t)args->scalarInput[0],args->scalarInput[1],&out);
    if(rc)return rc==2?kIOReturnBusy:kIOReturnBadArgument;
    memcpy(args->structureOutput,&out,sizeof(out));args->structureOutputSize=sizeof(out);
    return kIOReturnSuccess;
}
